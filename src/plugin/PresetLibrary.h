// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — every preset on this computer: the factory's, the user's own ones, and banks.
//
// A preset is a small JSON document (extension .miguelo):
//   { "format": "miguelo-preset", "version": 1, "name": "...", "category": "Bass", "author": "...",
//     "comment": "...", "modWheel": 0.5, "params": { "a1_wave": "Saw", "a1_volume": 82.0, "arp_on": true, ... } }
// Only values that differ from the Init patch are stored; choices are stored by name, toggles as
// booleans, numbers in real units. Unknown ids and names are ignored, so old and new versions of
// the plugin can read each other's presets. A bank (.miguelobank) is
//   { "format": "miguelo-bank", "version": 1, "name": "...", "presets": [ <preset>, ... ] }
//
// Both are ordinary files in the user folder, where people may rearrange them as they like. Presets and
// banks of Sylenth1 (.fxp, .fxb) are translated once, when they are imported.
#pragma once

#include "Favourites.h"
#include "engine/Params.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>
#include <optional>

namespace miguelo
{

struct PresetInfo
{
    juce::String name, category, author, comment;
    juce::String bank;              // the bank file or subfolder it lives in; empty for the factory's and single presets
    int slot = 0;                   // place in the bank file
    bool isInBankFile = false;      // as it was read: people also change the extension of a file
    int number = 0;                 // place in the list of its bank, counted from 1
    bool isFactory = false;
    bool isFavourite = false;       // the library tells this of the presets in its list
    juce::File file;                // the file that holds it; none for the factory's
    std::optional<float> modWheel;  // where loading it puts the modulation wheel, 0..1
    std::array<float, (size_t) kNumParams> values {};
};

using PresetList = std::vector<PresetInfo>;

/** One for all instances in the process. Message thread only. Sends a change message when the list changed. */
class PresetLibrary : public juce::ChangeBroadcaster
{
public:
    static const juce::StringArray& getCategories(); // "Bass", "Lead", "Pluck", "Pad", "Keys", "Arp", "Chord", "FX", "Drums", "User"
    static juce::File getUserFolder();
    /** Such a sound counts on the wheel being where it was when it was saved. */
    static bool usesModWheel (const std::array<float, (size_t) kNumParams>& values);
    /** By category and name, and after them in the same way those of each later version. They are part of the plugin, so any thread may
        ask. A number is for good, because songs choose a sound by it, and so is a name: the user's favourites know a sound by that. */
    static const PresetList& getFactoryPresets();
    /** The factory preset that a new instance plays: the signature sound of the synthesizer. */
    static int getStartPreset();

    /** Factory presets, then the user's own by category and name, then the banks in their own order.
        The user folder is read at the first call. */
    std::shared_ptr<const PresetList> getPresets();
    /** Reads what changed in the user folder since the last time. */
    void rescan();
    /** The same for the stars alone, which other processes give and take as well. */
    void rescanFavourites()                          { if (list != nullptr) publish(); }

    /** Writes a preset where its `bank` says: at the end of a bank file, into a subfolder, among the single ones, or into
        a new bank. Fails if there is one of this name already, unless told to replace it. Fills in the place it got. */
    juce::Result save (PresetInfo&, bool replace);
    /** Puts a sound into a bank file, before one that is there or in its place. */
    juce::Result paste (const PresetInfo& sound, const PresetInfo& there, bool replace);
    /** Gives a preset another name, and its file too. */
    juce::Result rename (PresetInfo&, const juce::String& name);
    /** Deletes a single preset, or takes one out of its bank. */
    juce::Result remove (const PresetInfo&);
    /** Deletes the files of a whole bank. */
    juce::Result removeBank (const juce::String& bank);
    /** Gives a preset of the list a star, or takes it away. */
    juce::Result setFavourite (const PresetInfo&, bool isFavourite);

    /** What an import brought: the (last) file it wrote, the number of sounds, and that of unreadable files. */
    struct Imported { juce::File file; int count = 0, skipped = 0; };
    /** Adds a file to the user folder: .miguelo, .miguelobank, or .fxp / .fxb of Sylenth1. Or everything in a
        folder and its subfolders: there, the single presets of each folder become one bank named after it. */
    juce::Result importFile (const juce::File&, Imported&, bool moreToCome = false);
    static bool canImport (const juce::String& path);
    static constexpr const char* kImportWildcard = "*.miguelo;*.miguelobank;*.fxp;*.fxb";

    //==== Files and JSON (also used by tests and offline tools; no message loop needed)
    static juce::Result readFile (const juce::File&, PresetList& dest, bool& isBank);
    static juce::Result writeBank (const juce::File&, const PresetList&);
    static juce::String fileNameFor (const juce::String& name); // without extension, one that every system accepts
    static juce::var toJson (const PresetInfo&);
    static bool fromJson (const juce::var&, PresetInfo& dest);
    static juce::String toText (const juce::var& json, bool onOneLine = false);

private:
    struct CachedFile { juce::Time modified; juce::int64 size = 0; PresetList presets; bool isBank = false; };

    /** Changes the sounds of a bank file next to the given one. */
    juce::Result editBank (const PresetInfo&, const std::function<void (juce::Array<juce::var>& sounds, int index)>&);
    static juce::Result importFolder (const juce::File&, Imported&);
    /** Without another list, only the stars may have changed. */
    void publish (std::shared_ptr<PresetList> latest = nullptr);

    std::map<juce::String, CachedFile> cache; // by path

    /** For the next rescan(): two versions within one tick of the file clock look the same. */
    void readAgain (const juce::File& file)          { cache[file.getFullPathName()].size = -1; }
    std::shared_ptr<const PresetList> list;
    Favourites favourites;
};

} // namespace miguelo
