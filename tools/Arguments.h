// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// What was typed after the name of a tool.
#pragma once
#include <juce_events/juce_events.h>

/** The arguments as text. juce::String would take every byte of an accented letter in argv for a letter of its own. */
inline juce::StringArray getArguments (int argc, char** argv)
{
   #if JUCE_WINDOWS
    juce::ignoreUnused (argc, argv); // in the old code page of the system
    return juce::JUCEApplicationBase::getCommandLineParameterArray();
   #else
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (juce::String (juce::CharPointer_UTF8 (argv[i])));
    return args;
   #endif
}
