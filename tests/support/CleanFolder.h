// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// A test that writes presets begins and ends with none, and without favourites.
#pragma once

#include "plugin/PresetLibrary.h"

namespace miguelo
{

/** Empties the (temporary) user folder. */
struct CleanFolder
{
    CleanFolder()  { clean(); }
    ~CleanFolder() { clean(); }
    static void clean()
    {
        const auto folder = PresetLibrary::getUserFolder();
        folder.deleteRecursively();
        folder.createDirectory();
        for (const auto& file : folder.getParentDirectory().findChildFiles (juce::File::findFilesAndDirectories, false, "favourites*")) file.deleteRecursively();
        juce::SharedResourcePointer<PresetLibrary>()->rescan();
    }
};

} // namespace miguelo
