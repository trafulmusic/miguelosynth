// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Everything that needs JUCE: host parameters, session state, presets, import, MIDI, the window.
// Usage: miguelo_plugin_tests [substring of the test names to run]
#include "support/MiniTest.h"

#include <juce_gui_basics/juce_gui_basics.h>

int main (int argc, char** argv)
{
    // Never touch the presets and settings of whoever runs this
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("miguelo-tests-" + juce::Uuid().toString());
   #if JUCE_WINDOWS
    _wputenv_s (L"MIGUELO_USER_DIR", folder.getFullPathName().toWideCharPointer());
   #else
    setenv ("MIGUELO_USER_DIR", folder.getFullPathName().toRawUTF8(), 1);
   #endif

    int result = 0;
    {
        const juce::ScopedJuceInitialiser_GUI juceIsRunning;
        result = minitest::run (argc > 1 ? argv[1] : "");
    }
    folder.deleteRecursively();
    return result;
}
