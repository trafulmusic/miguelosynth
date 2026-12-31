// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the presets that the user has given a star.
//
// They are in favourites.json, next to the folder of the presets:
//   { "format": "miguelo-favourites", "version": 1, "presets": [
//       { "name": "Going Bananas" },
//       { "name": "BS Ape", "file": "Animals/Zoo.miguelobank", "which": 1 } ] }
// The first one is the factory's, for it has no file. The other one is the second "BS Ape" in that file of the user's.
// What this version does not know about stays as it is.
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace miguelo
{

struct PresetInfo;

/** Part of the PresetLibrary. Everything here starts by reading the file, which another process may have changed. */
class Favourites
{
public:
    /** Which presets of a list have a star. */
    std::vector<bool> find (const std::vector<PresetInfo>&);
    /** Gives a preset of the list a star, or takes it away. */
    juce::Result set (const std::vector<PresetInfo>&, const PresetInfo&, bool isFavourite);

    /** A sound in a file, and the object that holds it there. The object remains the same when the sound gets another name or place. */
    struct Sound { juce::String name; juce::var json; };
    /** The plug-in has changed a file, perhaps also its name: each star goes with its sound. */
    void follow (const juce::File& fileBefore, const std::vector<Sound>& before, const juce::File& fileNow, const std::vector<Sound>& now);
    /** The plug-in has deleted a file. */
    void forget (const juce::File&);
    /** Whether the file can be read and written. If not, a star cannot go anywhere. */
    juce::Result check();

private:
    struct Entry
    {
        juce::var json;             // as it stands in the file
        juce::File file;            // none for the factory's
        juce::String name;
        int which = 0;              // of those with this name in the file

        void place (const juce::File&, const juce::String&, int);
    };
    juce::Result load();            // if this fails, the entries stay as they were
    juce::Result save();

    std::vector<Entry> entries;
    juce::var root;                 // the whole file
};

} // namespace miguelo
