cmake_minimum_required (VERSION 3.22)

# macOS: universal binary (Intel + Apple Silicon) unless told otherwise. Must be set before project().
if (CMAKE_GENERATOR STREQUAL "Xcode") # Xcode 27 makes projects for macOS 12 or later only, though its compiler still knows 11
    set (CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()
set (CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
if (APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set (CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
endif()

# Unless told otherwise. After project() it would be too late: for Visual C++ CMake chooses Debug, which is 40 times slower.
set (CMAKE_BUILD_TYPE Release CACHE STRING "Build type")

project (MigueloSynth VERSION 1.1.1 LANGUAGES C CXX)

if (APPLE)
    enable_language (OBJC OBJCXX)
endif()

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)
set (CMAKE_POSITION_INDEPENDENT_CODE ON)
set (CMAKE_CXX_VISIBILITY_PRESET hidden)
set (CMAKE_OBJC_VISIBILITY_PRESET hidden)
set (CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
set (CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# JUCE brings a lot that we never call: the linker leaves it out. Visual Studio does so by itself.
if (APPLE)
    add_link_options (-Wl,-dead_strip)
elseif (UNIX)
    add_compile_options (-ffunction-sections -fdata-sections)
    add_link_options (-Wl,--gc-sections)
endif()

# Self-contained Windows binaries: no Visual C++ redistributable needed.
set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option (MIGUELO_BUILD_PLUGIN "Build the plugin and standalone app (needs JUCE)" ON)
option (MIGUELO_BUILD_CLAP   "Also build the CLAP version" ON)
option (MIGUELO_BUILD_AAX    "Also build AAX (needs PACE signing to run in retail Pro Tools)" OFF)
option (MIGUELO_ASIO         "ASIO in the Windows app (its SDK: GPLv3 or an agreement with Steinberg)" OFF)
option (MIGUELO_BUILD_TESTS  "Build the test suite" ON)
option (MIGUELO_BUILD_TOOLS  "Build the offline render / screenshot tools" OFF)
option (MIGUELO_COPY_AFTER_BUILD "Install the plugins into the user's plugin folders after building" OFF)

find_program (CCACHE_PROGRAM ccache)
if (CCACHE_PROGRAM AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    set (CMAKE_C_COMPILER_LAUNCHER   "${CCACHE_PROGRAM}")
    set (CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

#==============================================================================
# DSP engine and preset import: plain C++20, no dependencies
file (GLOB MIGUELO_ENGINE_SOURCES CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/*.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/fx/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/fx/*.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/import/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/import/*.h")
add_library (miguelo_engine STATIC ${MIGUELO_ENGINE_SOURCES})
target_include_directories (miguelo_engine PUBLIC src)

if (MSVC)
    target_compile_options (miguelo_engine PRIVATE /W4 $<$<NOT:$<CONFIG:Debug>>:/O2> /fp:precise)
else()
    target_compile_options (miguelo_engine PRIVATE -Wall -Wextra -Wshadow $<$<NOT:$<CONFIG:Debug>>:-O3> -fno-math-errno)
endif()

#==============================================================================
if (MIGUELO_BUILD_TESTS)
    enable_testing()
    find_package (Threads REQUIRED)
    file (GLOB MIGUELO_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
    add_executable (miguelo_tests ${MIGUELO_TEST_SOURCES})
    target_include_directories (miguelo_tests PRIVATE tests)
    target_link_libraries (miguelo_tests PRIVATE miguelo_engine Threads::Threads)
    add_test (NAME engine COMMAND miguelo_tests)
endif()

if (NOT MIGUELO_BUILD_PLUGIN)
    return()
endif()

#==============================================================================
# Third-party code, pinned to exact commits.
# Offline or custom checkouts: -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
include (FetchContent)
FetchContent_Declare (JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a # 9.0.7
    GIT_PROGRESS   TRUE)
FetchContent_MakeAvailable (JUCE)
if (NOT FETCHCONTENT_SOURCE_DIR_JUCE)
    include (cmake/patch-juce.cmake)
endif()

if (MIGUELO_BUILD_CLAP)
    set (CLAP_JUCE_EXTENSIONS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare (clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG        b37119e4ddf7da3cc386370ae51831c6b37c0333
        GIT_PROGRESS   TRUE)
    FetchContent_MakeAvailable (clap_juce_extensions)
endif()

#==============================================================================
set (MIGUELO_FORMATS VST3 Standalone LV2)
if (APPLE)
    list (APPEND MIGUELO_FORMATS AU)
endif()
if (MIGUELO_BUILD_AAX)
    list (APPEND MIGUELO_FORMATS AAX)
endif()
if (WIN32) # JUCE would copy the VST3 into Program Files, which only administrators may change
    file (TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/Programs/Common" MIGUELO_USER_PLUGINS)
    set (MIGUELO_COPY_DIRS VST3_COPY_DIR "${MIGUELO_USER_PLUGINS}/VST3")
endif()

juce_add_plugin (MigueloSynth
    PRODUCT_NAME                "Miguelo Synth"
    PLUGIN_NAME                 "Miguelo Synth"
    DESCRIPTION                 "Virtual analogue synthesizer with a banana inside"
    COMPANY_NAME                "Traful"
    COMPANY_WEBSITE             "https://traful.store"
    COMPANY_COPYRIGHT           "Copyright (c) 2026 Traful"
    BUNDLE_ID                   com.miguelo.miguelosynth
    PLUGIN_MANUFACTURER_CODE    Migu
    PLUGIN_CODE                 Mgsy
    FORMATS                     ${MIGUELO_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES             Instrument Synth Stereo
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    AAX_CATEGORY                SWGenerators
    LV2URI                      "urn:miguelo:miguelo-synth"
    ICON_BIG                    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/icon.png"
    HARDENED_RUNTIME_ENABLED    TRUE
    HARDENED_RUNTIME_OPTIONS    com.apple.security.device.audio-input
    MICROPHONE_PERMISSION_ENABLED TRUE # for macOS, the inputs of an audio interface are microphones, and JUCE runs those too
    MICROPHONE_PERMISSION_TEXT  "Miguelo Synth only plays and records nothing. macOS asks because your audio interface has inputs, too."
    BLUETOOTH_PERMISSION_ENABLED TRUE # macOS ends an app that opens the window for Bluetooth keyboards without this
    BLUETOOTH_PERMISSION_TEXT   "Miguelo Synth uses Bluetooth to connect MIDI keyboards."
    ${MIGUELO_COPY_DIRS}
    COPY_PLUGIN_AFTER_BUILD     ${MIGUELO_COPY_AFTER_BUILD})

file (GLOB_RECURSE MIGUELO_PLUGIN_SOURCES CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/*.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/*.h")
target_sources (MigueloSynth PRIVATE ${MIGUELO_PLUGIN_SOURCES})
target_include_directories (MigueloSynth PUBLIC src)

file (GLOB MIGUELO_FACTORY_PRESETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/presets/factory/*.miguelobank")
juce_add_binary_data (MigueloAssets
    HEADER_NAME MigueloAssets.h
    NAMESPACE   MigueloAssets
    SOURCES
        assets/fonts/Fredoka-Medium.ttf
        assets/fonts/Fredoka-SemiBold.ttf
        assets/fonts/Fredoka-Bold.ttf
        assets/fonts/LilitaOne-Regular.ttf
        ${MIGUELO_FACTORY_PRESETS})

target_compile_definitions (MigueloSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries (MigueloSynth
    PRIVATE
        miguelo_engine
        MigueloAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# The Linux app speaks JACK, too, where the headers are there to build it. It finds the library itself when it runs.
if (UNIX AND NOT APPLE)
    find_path (JACK_INCLUDE_DIR jack/jack.h)
    if (JACK_INCLUDE_DIR)
        target_compile_definitions (MigueloSynth PUBLIC JUCE_JACK=1)
    endif()
endif()

if (WIN32 AND MIGUELO_ASIO)
    target_compile_definitions (MigueloSynth PUBLIC JUCE_ASIO=1)
endif()

if (MIGUELO_BUILD_CLAP)
    clap_juce_extensions_plugin (TARGET MigueloSynth
        CLAP_ID       "com.miguelo.miguelosynth"
        CLAP_FEATURES instrument synthesizer stereo)
    if (WIN32) # version, publisher and icon, which JUCE only gives to its own formats
        target_link_libraries (MigueloSynth_CLAP PRIVATE MigueloSynth_rc_lib)
    endif()
    if (WIN32 AND MIGUELO_COPY_AFTER_BUILD) # the extensions only do it for macOS and Linux
        add_custom_command (TARGET MigueloSynth_CLAP POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${MIGUELO_USER_PLUGINS}/CLAP"
            COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:MigueloSynth_CLAP>" "${MIGUELO_USER_PLUGINS}/CLAP/Miguelo Synth.clap"
            VERBATIM)
    endif()
endif()

#==============================================================================
# Console programs that link the plugin's own objects instead of compiling JUCE a second time
function (miguelo_add_console_app name)
    add_executable (${name} ${ARGN})
    target_include_directories (${name} PRIVATE tests $<TARGET_PROPERTY:MigueloSynth,INCLUDE_DIRECTORIES>)
    target_compile_definitions (${name} PRIVATE $<TARGET_PROPERTY:MigueloSynth,COMPILE_DEFINITIONS>)
    target_link_libraries (${name} PRIVATE MigueloSynth)
endfunction()

if (MIGUELO_BUILD_TESTS)
    # State, presets, MIDI learn, editor: everything that needs JUCE
    file (GLOB MIGUELO_PLUGIN_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin/*.cpp")
    if (MIGUELO_PLUGIN_TEST_SOURCES)
        miguelo_add_console_app (miguelo_plugin_tests ${MIGUELO_PLUGIN_TEST_SOURCES})
        add_test (NAME plugin COMMAND miguelo_plugin_tests)
        if (MSVC) # some of them have several synths on the stack, which is 8 MB elsewhere and 1 MB here
            target_link_options (miguelo_plugin_tests PRIVATE /STACK:8388608)
        endif()
    endif()

    # The Audio Unit, from the point of view of a host
    if (APPLE)
        add_executable (miguelo_au_tests tests/mac/test_audio_unit.mm)
        add_dependencies (miguelo_au_tests MigueloSynth_AU)
        target_include_directories (miguelo_au_tests PRIVATE tests)
        target_compile_options (miguelo_au_tests PRIVATE -Wall -Wextra -Wshadow -fobjc-arc)
        target_link_libraries (miguelo_au_tests PRIVATE "-framework AudioToolbox" "-framework Foundation")
        add_test (NAME audio_unit COMMAND miguelo_au_tests "$<TARGET_BUNDLE_DIR:MigueloSynth_AU>")
    endif()

    # The VST3 and the CLAP, too, by their own interfaces
    if (UNIX AND NOT APPLE)
        add_executable (miguelo_host_tests tests/host/test_host.cpp)
        target_include_directories (miguelo_host_tests PRIVATE tests)
        target_include_directories (miguelo_host_tests SYSTEM PRIVATE $<TARGET_PROPERTY:juce::juce_vst3_headers,INTERFACE_INCLUDE_DIRECTORIES>)
        target_compile_options (miguelo_host_tests PRIVATE -Wall -Wextra -Wshadow)
        target_link_libraries (miguelo_host_tests PRIVATE ${CMAKE_DL_LIBS})

        # A copy of JUCE of your own may be without the points of the automation. The downloaded one must have them
        file (STRINGS "${juce_SOURCE_DIR}/modules/juce_audio_processors_headless/utilities/juce_VST3ClientExtensions.h" MIGUELO_POINTS
              REGEX "define JUCE_VST3_PARAMETER_POINTS")
        if (MIGUELO_POINTS OR NOT FETCHCONTENT_SOURCE_DIR_JUCE)
            add_dependencies (miguelo_host_tests MigueloSynth_VST3)
            add_test (NAME vst3 COMMAND miguelo_host_tests "$<TARGET_FILE:MigueloSynth_VST3>")
        else()
            message (STATUS "This copy of JUCE is not corrected by cmake/patch-juce.cmake: VST3 hosts have one value of automation per block, and there is no test of it")
        endif()
        if (MIGUELO_BUILD_CLAP)
            target_include_directories (miguelo_host_tests SYSTEM PRIVATE $<TARGET_PROPERTY:clap,INTERFACE_INCLUDE_DIRECTORIES>)
            add_dependencies (miguelo_host_tests MigueloSynth_CLAP)
            add_test (NAME clap COMMAND miguelo_host_tests "$<TARGET_FILE:MigueloSynth_CLAP>")
        endif()
    endif()
endif()

if (MIGUELO_BUILD_TOOLS)
    file (GLOB MIGUELO_TOOL_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.cpp")
    foreach (source IN LISTS MIGUELO_TOOL_SOURCES)
        get_filename_component (name "${source}" NAME_WE)
        miguelo_add_console_app (${name} "${source}")
    endforeach()
endif()
