// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "PresetLibrary.h"

#include "TextFile.h"
#include "import/SylenthPreset.h"

#include <MigueloAssets.h>

#include <algorithm>
#include <set>

namespace miguelo
{
namespace
{
constexpr const char* kPresetExtension = ".miguelo";
constexpr const char* kBankExtension = ".miguelobank";
constexpr juce::int64 kMaxFileSize = 64 << 20;
constexpr int kMaxBankSize = 50000; // sounds

/** Shortest decimal that still identifies the value, so preset files stay readable. */
double tidy (float v)
{
    if (std::fabs (v) < 1.0e-9f) return 0.0;
    const double magnitude = std::pow (10.0, 5.0 - std::ceil (std::log10 (std::fabs ((double) v))));
    return std::round ((double) v * magnitude) / magnitude;
}

void sortByCategory (PresetList& list)
{
    auto rank = [] (const juce::String& c)
    {
        const int i = PresetLibrary::getCategories().indexOf (c, true);
        return i < 0 ? 1000 : i;
    };
    std::stable_sort (list.begin(), list.end(), [&rank] (const PresetInfo& a, const PresetInfo& b)
    {
        const int ra = rank (a.category), rb = rank (b.category);
        return ra != rb ? ra < rb : a.name.compareNatural (b.name) < 0;
    });
}

/** Counts the presets of each bank. */
void setNumbers (PresetList& list)
{
    for (size_t i = 0; i < list.size(); ++i)
    {
        const bool isFirst = i == 0 || list[i].isFactory != list[i - 1].isFactory || list[i].bank != list[i - 1].bank;
        list[i].number = isFirst ? 1 : list[i - 1].number + 1;
    }
}

/** The wanted name, or that with a number: the first that is free or that already holds the same text. */
juce::File placeFor (const juce::File& wanted, const juce::String& text)
{
    auto place = wanted;
    for (int n = 2; place.exists() && place.loadFileAsString() != text; ++n)
        place = wanted.getSiblingFile (wanted.getFileNameWithoutExtension() + " (" + juce::String (n) + ")" + wanted.getFileExtension());
    return place;
}

std::vector<uint8_t> inflate (const uint8_t* data, size_t size)
{
    juce::MemoryInputStream packed (data, size, false);
    juce::GZIPDecompressorInputStream stream (&packed, false, juce::GZIPDecompressorInputStream::zlibFormat);
    juce::MemoryBlock block;
    stream.readIntoMemoryBlock (block, 32 << 20); // far more than any bank needs
    const auto* bytes = static_cast<const uint8_t*> (block.getData());
    return { bytes, bytes + block.getSize() };
}

/** Macs like to write a letter with an accent as two characters. JUCE lists files, and people type, with one. */
juce::String withWholeLetters (const juce::String& name)
{
   #if JUCE_MAC
    return name.convertToPrecomposedUnicode();
   #else
    return name;
   #endif
}

juce::Result readSylenthFile (const juce::File& file, PresetList& dest, bool& isBank)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data)) return juce::Result::fail ("Could not read " + file.getFileName());

    sylenth::File content;
    if (const auto error = sylenth::parse (static_cast<const uint8_t*> (data.getData()), data.getSize(), inflate, content); ! error.empty())
        return juce::Result::fail (file.getFileName() + ": " + juce::String (error));

    isBank = content.isBank || content.patches.size() > 1;
    const auto title = withWholeLetters (file.getFileNameWithoutExtension());
    for (const auto& patch : content.patches)
    {
        PresetInfo p;
        p.name = juce::String::fromUTF8 (patch.name.c_str()).trim();
        if (p.name.isEmpty() || (! isBank && p.name.equalsIgnoreCase ("Init"))) p.name = title;

        // The name usually tells the kind of sound, else perhaps that of the bank does
        auto category = sylenth::guessCategory (p.name.toStdString());
        if (category == "User") category = sylenth::guessCategory (title.toStdString());
        p.category = category;
        p.comment = "Imported from " + withWholeLetters (file.getFileName());
        if (content.isNewer) p.comment << ", made with a newer version: something may be missing";
        sylenth::toParameters (patch, p.values.data());

        if (PresetLibrary::usesModWheel (p.values)) p.modWheel = patch.raw[sylenth::ModWheel];
        dest.push_back (std::move (p));
    }
    return juce::Result::ok();
}
} // namespace

//==============================================================================
const juce::StringArray& PresetLibrary::getCategories()
{
    static const juce::StringArray c { "Bass", "Lead", "Pluck", "Pad", "Keys", "Arp", "Chord", "FX", "Drums", "User" };
    return c;
}

bool PresetLibrary::usesModWheel (const std::array<float, (size_t) kNumParams>& values)
{
    for (int m = 0; m < kNumMiscSlots; ++m)
        if ((ModSource) (int) values[(size_t) miscParam (m, MiscSource)] == ModSource::ModWheel) return true;
    return false;
}

juce::File PresetLibrary::getUserFolder()
{
    const auto overridden = juce::SystemStats::getEnvironmentVariable ("MIGUELO_USER_DIR", {});
    if (juce::File::isAbsolutePath (overridden))
        return juce::File (overridden).getChildFile ("Presets");

   #if JUCE_MAC
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
   #elif JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
   #else
    const auto xdg = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    const auto base = juce::File::isAbsolutePath (xdg) ? juce::File (xdg)
                                                       : juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/share");
   #endif
    return base.getChildFile ("Miguelo Synth").getChildFile ("Presets");
}

juce::String PresetLibrary::fileNameFor (const juce::String& name)
{
    juce::String s;
    for (auto t = name.getCharPointer(); ! t.isEmpty();)
        if (const auto c = t.getAndAdvance(); c >= 32) s << juce::String::charToString (c);
    s = juce::File::createLegalFileName (withWholeLetters (s)).trimCharactersAtStart ("~. ").trimCharactersAtEnd (". "); // "~x" would be a home folder
    while (s.getNumBytesAsUTF8() > 200) s = s.dropLastCharacters (1); // room for the extension and for a temporary file

    static const juce::StringArray devices { "CON", "PRN", "AUX", "NUL" }; // of Windows, whatever the extension
    const auto stem = s.upToFirstOccurrenceOf (".", false, false).trim();
    const bool isDevice = devices.contains (stem, true) || (stem.length() == 4 && (stem.startsWithIgnoreCase ("COM") || stem.startsWithIgnoreCase ("LPT")));
    return s.isEmpty() || isDevice ? ("Preset " + s).trim() : s;
}

//==============================================================================
juce::var PresetLibrary::toJson (const PresetInfo& preset)
{
    auto params = std::make_unique<juce::DynamicObject>();
    for (int i = 0; i < kNumParams; ++i)
    {
        const auto& info = paramInfo (i);
        const float v = preset.values[(size_t) i];
        if (! info.inPreset || std::fabs (valueToNormalised (info, v) - valueToNormalised (info, info.def)) < 1.0e-5f) continue;

        const juce::Identifier id { juce::String (info.id) };
        switch (info.type)
        {
            case ParamType::Bool:   params->setProperty (id, v >= 0.5f); break;
            case ParamType::Choice: params->setProperty (id, juce::String (valueToText (info, v))); break;
            case ParamType::Int:    params->setProperty (id, juce::roundToInt (v)); break;
            case ParamType::Float:  params->setProperty (id, tidy (v)); break;
        }
    }

    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("format", "miguelo-preset");
    root->setProperty ("version", 1);
    root->setProperty ("name", preset.name);
    root->setProperty ("category", preset.category);
    root->setProperty ("author", preset.author);
    if (preset.comment.isNotEmpty()) root->setProperty ("comment", preset.comment);
    if (preset.modWheel.has_value()) root->setProperty ("modWheel", tidy (*preset.modWheel));
    root->setProperty ("params", juce::var (params.release()));
    return juce::var (root.release());
}

juce::String PresetLibrary::toText (const juce::var& json, bool onOneLine)
{
    juce::MemoryOutputStream out;
    out.setNewLineString ("\n");
    juce::JSON::writeToStream (out, json, juce::JSON::FormatOptions().withSpacing (onOneLine ? juce::JSON::Spacing::none : juce::JSON::Spacing::multiLine)
                                                                      .withMaxDecimalPlaces (6));
    return out.toUTF8();
}

bool PresetLibrary::fromJson (const juce::var& json, PresetInfo& dest)
{
    const auto* params = json.getProperty ("params", {}).getDynamicObject();
    if (params == nullptr) return false;

    auto isNumber = [] (const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };

    dest.name = json.getProperty ("name", "Untitled").toString().substring (0, 64);
    dest.category = json.getProperty ("category", "User").toString().substring (0, 32);
    dest.author = json.getProperty ("author", "").toString().substring (0, 64);
    dest.comment = json.getProperty ("comment", "").toString().substring (0, 500);
    if (const auto wheel = json.getProperty ("modWheel", {}); isNumber (wheel)) dest.modWheel = juce::jlimit (0.0f, 1.0f, (float) wheel);
    getDefaultValues (dest.values.data());

    for (const auto& entry : params->getProperties())
    {
        const int index = findParam (entry.name.toString().toStdString());
        if (index < 0) continue;

        const auto& info = paramInfo (index);
        if (! info.inPreset) continue;

        const auto& v = entry.value;
        if (v.isString())       dest.values[(size_t) index] = textToValue (info, v.toString().toStdString());
        else if (v.isBool())    dest.values[(size_t) index] = (bool) v ? 1.0f : 0.0f;
        else if (isNumber (v))  dest.values[(size_t) index] = sanitiseValue (info, (float) (double) v);
    }
    return true;
}

namespace
{
PresetList loadFactoryPresets()
{
    // Songs choose the sounds by their numbers, which must not change. So those that a later version brings are in a bank of
    // their own, "Series2", "Series3" and so on, and come after all the ones that were there before
    std::map<int, PresetList> series;
    for (int i = 0; i < MigueloAssets::namedResourceListSize; ++i)
    {
        const auto* resource = MigueloAssets::namedResourceList[i];
        if (! juce::String (MigueloAssets::getNamedResourceOriginalFilename (resource)).endsWithIgnoreCase (kBankExtension)) continue;

        int size = 0;
        const char* data = MigueloAssets::getNamedResource (resource, size);
        const auto bank = juce::JSON::parse (juce::String::fromUTF8 (data, size));
        auto& sounds = series[bank.getProperty ("name", {}).toString().getTrailingIntValue()]; // 0 for "Bass", "Lead" and the rest
        if (const auto* items = bank.getProperty ("presets", {}).getArray())
            for (const auto& item : *items)
                if (PresetInfo p; PresetLibrary::fromJson (item, p))
                {
                    p.isFactory = true;
                    sounds.push_back (std::move (p));
                }
    }

    PresetList result;
    for (auto& [number, sounds] : series)
    {
        sortByCategory (sounds);
        result.insert (result.end(), sounds.begin(), sounds.end());
    }
    setNumbers (result);
    return result;
}
}

const PresetList& PresetLibrary::getFactoryPresets()
{
    static const PresetList presets = loadFactoryPresets();
    return presets;
}

int PresetLibrary::getStartPreset()
{
    const auto& presets = getFactoryPresets();
    const auto found = std::find_if (presets.begin(), presets.end(), [] (const PresetInfo& p) { return p.name == "Going Bananas"; });
    return found != presets.end() ? (int) (found - presets.begin()) : 0;
}

//==============================================================================
bool PresetLibrary::canImport (const juce::String& path)
{
    const auto file = juce::File::createFileWithoutCheckingPath (path);
    return file.hasFileExtension ("miguelo;miguelobank;fxp;fxb") || file.isDirectory();
}

juce::Result PresetLibrary::readFile (const juce::File& file, PresetList& dest, bool& isBank)
{
    if (! file.existsAsFile()) return juce::Result::fail ("There is no file " + file.getFileName());
    if (file.getSize() > kMaxFileSize) return juce::Result::fail (file.getFileName() + " is too big for a preset file.");
    if (file.hasFileExtension ("fxp;fxb")) return readSylenthFile (file, dest, isBank);

    const auto json = juce::JSON::parse (file);
    const auto* items = json.getProperty ("presets", {}).getArray();
    isBank = items != nullptr;
    if (isBank)
    {
        if (items->size() > kMaxBankSize) return juce::Result::fail (file.getFileName() + " has too many sounds for a bank.");
        for (const auto& item : *items)
            if (PresetInfo p; fromJson (item, p)) dest.push_back (std::move (p));
    }
    else if (PresetInfo p; fromJson (json, p))
        dest.push_back (std::move (p));

    return dest.empty() ? juce::Result::fail (file.getFileName() + " is not a Miguelo Synth preset or bank.") : juce::Result::ok();
}

namespace
{
juce::var bankToJson (const juce::String& name, const juce::Array<juce::var>& items)
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("format", "miguelo-bank");
    root->setProperty ("version", 1);
    root->setProperty ("name", name);
    root->setProperty ("presets", items);
    return juce::var (root.release());
}

juce::var bankToJson (const juce::String& name, const PresetList& presets)
{
    juce::Array<juce::var> items;
    for (const auto& p : presets) items.add (PresetLibrary::toJson (p));
    return bankToJson (name, items);
}

/** One of our own files as it is written, also what this version does not know about it. Void for others. */
juce::var originalJson (const juce::File& file) { return file.hasFileExtension ("miguelo;miguelobank") ? juce::JSON::parse (file) : juce::var(); }
}

juce::Result PresetLibrary::writeBank (const juce::File& file, const PresetList& presets)
{
    if ((int) presets.size() > kMaxBankSize) return juce::Result::fail ("A bank has room for " + juce::String (kMaxBankSize) + " sounds."); // it could not be read again
    return writeTextFile (file, toText (bankToJson (file.getFileNameWithoutExtension(), presets)));
}

//==============================================================================
std::shared_ptr<const PresetList> PresetLibrary::getPresets()
{
    if (list == nullptr) rescan();
    return list;
}

void PresetLibrary::rescan()
{
    const auto folder = getUserFolder();
    std::map<juce::String, CachedFile> found;
    bool changed = list == nullptr;
    for (const auto& file : folder.findChildFiles (juce::File::findFiles, true, juce::String ("*") + kPresetExtension + ";*" + kBankExtension, juce::File::FollowSymlinks::noCycles))
    {
        if (file.getFileName().startsWithChar ('.')) continue; // what an interrupted save has left behind
        const auto path = file.getFullPathName();
        const auto modified = file.getLastModificationTime();
        const auto size = file.getSize();
        if (const auto it = cache.find (path); it != cache.end() && it->second.modified == modified && it->second.size == size)
        {
            found[path] = std::move (it->second);
            continue;
        }

        CachedFile entry { modified, size, {} };
        changed = true;
        if (readFile (file, entry.presets, entry.isBank).wasOk())
        {
            int slot = 0;
            for (auto& p : entry.presets)
            {
                p.file = file;
                p.slot = entry.isBank ? slot++ : 0;
                p.isInBankFile = entry.isBank;
            }
        }
        else entry.size = -1; // it may only be locked, or not here yet: try again the next time
        found[path] = std::move (entry);
    }
    for (auto& [path, entry] : found)
    {
        // Named after its place in the folder, for there may be another one of this name elsewhere. Also for
        // files that are as they were: a folder of this name may have come or gone in the meantime.
        if (entry.presets.empty()) continue;
        const auto file = entry.presets.front().file;
        const auto place = entry.isBank ? file.withFileExtension ({}) : file.getParentDirectory();
        const auto bank = place == folder ? juce::String()
                        : place.getRelativePathFrom (folder).replaceCharacter (juce::File::getSeparatorChar(), '/') + (entry.isBank && place.isDirectory() ? " (bank)" : "");
        for (auto& p : entry.presets)
            if (std::exchange (p.bank, bank) != bank) changed = true;
    }
    changed = changed || found.size() != cache.size();
    cache = std::move (found);
    if (! changed) { publish(); return; }

    // Single presets by category and name, within their folder; what comes in a bank file keeps its order
    PresetList own, banked;
    for (const auto& [path, entry] : cache)
        for (const auto& p : entry.presets) (p.bank.isEmpty() ? own : banked).push_back (p);
    sortByCategory (own);
    sortByCategory (banked);
    std::stable_sort (banked.begin(), banked.end(), [] (const PresetInfo& a, const PresetInfo& b)
    {
        const int natural = a.bank.compareNatural (b.bank), order = natural != 0 ? natural : a.bank.compare (b.bank); // "Zoo" and "zoo"
        return order != 0 ? order < 0 : a.slot < b.slot;
    });

    auto all = std::make_shared<PresetList> (getFactoryPresets());
    all->reserve (all->size() + own.size() + banked.size());
    all->insert (all->end(), std::make_move_iterator (own.begin()), std::make_move_iterator (own.end()));
    all->insert (all->end(), std::make_move_iterator (banked.begin()), std::make_move_iterator (banked.end()));
    setNumbers (*all);
    publish (std::move (all));
}

void PresetLibrary::publish (std::shared_ptr<PresetList> latest)
{
    const auto stars = favourites.find (latest != nullptr ? *latest : *list);
    if (latest == nullptr)
    {
        if (std::equal (stars.begin(), stars.end(), list->begin(), [] (bool star, const PresetInfo& p) { return star == p.isFavourite; })) return;
        latest = std::make_shared<PresetList> (*list); // others are reading the old one
    }
    for (size_t i = 0; i < stars.size(); ++i) (*latest)[i].isFavourite = stars[i];
    list = std::move (latest);
    sendChangeMessage();
}

juce::Result PresetLibrary::setFavourite (const PresetInfo& preset, bool isFavourite)
{
    const auto result = favourites.set (*getPresets(), preset, isFavourite);
    publish();
    return result;
}

//==============================================================================
namespace
{
juce::Result discard (const juce::File& file)
{
    const bool isTest = juce::File::isAbsolutePath (juce::SystemStats::getEnvironmentVariable ("MIGUELO_USER_DIR", {})); // nobody wants to find those files in the Trash
    return (! isTest && file.moveToTrash()) || file.deleteFile() ? juce::Result::ok() : juce::Result::fail ("Could not delete " + file.getFileName());
}

/** What a bank file holds, with the names that the list shows. */
std::vector<Favourites::Sound> soundsIn (const juce::Array<juce::var>& items)
{
    std::vector<Favourites::Sound> sounds;
    for (const auto& item : items)
        if (PresetInfo p; PresetLibrary::fromJson (item, p)) sounds.push_back ({ p.name, item });
    return sounds;
}

}

juce::Result PresetLibrary::editBank (const PresetInfo& preset, const std::function<void (juce::Array<juce::var>&, int)>& edit)
{
    // The other sounds stay as they are written, also what this version does not know about them
    const auto json = juce::JSON::parse (preset.file);
    auto* items = json.getProperty ("presets", {}).getArray();
    int count = 0, found = -1;
    for (int i = 0; items != nullptr && i < items->size(); ++i)
        if (PresetInfo p; fromJson (items->getReference (i), p) && count++ == preset.slot && p.name == preset.name && p.values == preset.values) found = i;

    auto result = juce::Result::fail ("The bank has changed. Please try again.");
    if (found >= 0)
    {
        const auto before = soundsIn (*items);
        edit (*items, found);
        result = items->isEmpty() ? discard (preset.file) : writeTextFile (preset.file, toText (json));
        if (result.wasOk()) favourites.follow (preset.file, before, preset.file, soundsIn (*items));
    }
    readAgain (preset.file);
    rescan();
    return result;
}

juce::Result PresetLibrary::save (PresetInfo& preset, bool replace)
{
    if (preset.name.trim().isEmpty()) return juce::Result::fail ("The preset needs a name.");

    rescan(); // another program may have saved one of this name

    // What counts is the name in the list: other names can give the same file name, and people rename files
    const PresetInfo* same = nullptr;
    const PresetInfo* last = nullptr; // of its bank
    const auto presets = getPresets();
    for (const auto& p : *presets)
        if (! p.isFactory && p.bank == preset.bank)
        {
            last = &p;
            // Of several with this name, the one that is loaded
            if (p.name == preset.name && (same == nullptr || (p.file == preset.file && p.slot == preset.slot))) same = &p;
        }
    if (same != nullptr && ! replace) return juce::Result::fail ("A preset called \"" + preset.name + "\" already exists.");

    if (last != nullptr && last->isInBankFile)
    {
        const auto json = toJson (preset);
        preset.file = last->file;
        preset.slot = same != nullptr ? same->slot : last->slot + 1;
        return editBank (same != nullptr ? *same : *last, [&json, same] (juce::Array<juce::var>& sounds, int index)
        {
            if (same != nullptr) sounds.set (index, json);
            else                 sounds.insert (index + 1, json);
        });
    }

    const bool isNewBank = last == nullptr && preset.bank.isNotEmpty();
    const auto folder = last != nullptr ? last->file.getParentDirectory() : getUserFolder();
    preset.file = same != nullptr ? same->file
                                  : folder.getChildFile (isNewBank ? fileNameFor (preset.bank) + kBankExtension : fileNameFor (preset.name) + kPresetExtension).getNonexistentSibling();
    preset.slot = 0;
    if (isNewBank) preset.bank = preset.file.getFileNameWithoutExtension();
    const auto result = isNewBank ? writeBank (preset.file, { preset }) : writeTextFile (preset.file, toText (toJson (preset)));
    readAgain (preset.file);
    if (result.wasOk())
    {
        rescan();
        for (const auto& p : *list)
            if (p.file == preset.file) preset.bank = p.bank; // another one if there is an empty folder of this name
    }
    return result;
}

juce::Result PresetLibrary::paste (const PresetInfo& sound, const PresetInfo& there, bool replace)
{
    if (! there.isInBankFile) return juce::Result::fail ("\"" + there.name + "\" is not in a bank file.");
    return editBank (there, [json = toJson (sound), replace] (juce::Array<juce::var>& sounds, int index)
    {
        if (replace) sounds.set (index, json);
        else         sounds.insert (index, json);
    });
}

juce::Result PresetLibrary::rename (PresetInfo& preset, const juce::String& name)
{
    if (preset.isFactory) return juce::Result::fail ("Factory presets keep their names.");
    if (name.trim().isEmpty()) return juce::Result::fail ("The preset needs a name.");
    if (name == preset.name) return juce::Result::ok();
    if (preset.isFavourite) // or it would lose its star
        if (const auto r = favourites.check(); r.failed()) return r;

    auto result = juce::Result::ok();
    if (preset.isInBankFile) // where the names need not differ
    {
        result = editBank (preset, [&name] (juce::Array<juce::var>& sounds, int index) { sounds.getReference (index).getDynamicObject()->setProperty ("name", name); });
    }
    else
    {
        const auto presets = getPresets();
        for (const auto& p : *presets)
            if (! p.isFactory && p.bank == preset.bank && p.name == name) return juce::Result::fail ("A preset called \"" + name + "\" already exists.");

        const auto json = juce::JSON::parse (preset.file);
        if (json.getDynamicObject() == nullptr) return juce::Result::fail ("Could not read " + preset.file.getFileName());
        json.getDynamicObject()->setProperty ("name", name);
        const auto before = preset.file;
        result = writeTextFile (preset.file, toText (json));
        readAgain (preset.file);
        if (auto file = preset.file.getSiblingFile (fileNameFor (name) + kPresetExtension); result.wasOk() && file != preset.file)
        {
            file = file.getNonexistentSibling();
            if (preset.file.moveFileTo (file)) preset.file = file;
        }
        if (result.wasOk()) favourites.follow (before, { { preset.name, json } }, preset.file, { { name, json } });
        rescan();
    }
    if (result.wasOk()) preset.name = name;
    return result;
}

juce::Result PresetLibrary::removeBank (const juce::String& bank)
{
    std::set<juce::String> paths; // a bank file holds many presets
    const auto presets = getPresets();
    for (const auto& p : *presets)
        if (! p.isFactory && p.bank == bank && bank.isNotEmpty()) paths.insert (p.file.getFullPathName());

    auto result = juce::Result::ok();
    for (const auto& path : paths)
    {
        const juce::File file (path);
        if (const auto r = discard (file); r.failed()) result = r;
        else favourites.forget (file);
        if (const auto folder = file.getParentDirectory(); folder != getUserFolder() && folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles) == 0)
        {
            folder.getChildFile (".DS_Store").deleteFile(); // the Finder leaves one in every folder that it has shown
            folder.deleteFile(); // not if there are other hidden files
        }
    }
    rescan();
    return result;
}

juce::Result PresetLibrary::remove (const PresetInfo& preset)
{
    if (preset.isFactory) return juce::Result::fail ("Factory presets cannot be deleted.");
    if (preset.isInBankFile) return editBank (preset, [] (juce::Array<juce::var>& sounds, int index) { sounds.remove (index); });

    const auto result = discard (preset.file);
    if (result.wasOk()) favourites.forget (preset.file);
    rescan();
    return result;
}

namespace
{
/** Puts what was read into the user folder, unless it is there already. */
juce::Result add (juce::String title, const PresetList& presets, bool isBank, PresetLibrary::Imported& imported, juce::var json)
{
    if ((int) presets.size() > kMaxBankSize) return juce::Result::fail (title + " has too many sounds for a bank.");
    title = title.trim().isEmpty() ? juce::String ("Imported") : PresetLibrary::fileNameFor (title);
    if (json.isVoid()) json = isBank ? bankToJson (title, presets) : PresetLibrary::toJson (presets.front());
    const auto text = PresetLibrary::toText (json);
    const auto target = placeFor (PresetLibrary::getUserFolder().getChildFile (title + (isBank ? kBankExtension : kPresetExtension)), text);
    if (! target.existsAsFile())
        if (const auto r = writeTextFile (target, text); r.failed()) return r;

    imported.file = target;
    imported.count += (int) presets.size();
    return juce::Result::ok();
}
}

juce::Result PresetLibrary::importFile (const juce::File& source, Imported& imported, bool moreToCome)
{
    imported = {};
    auto result = juce::Result::ok();
    if (source.isDirectory())
        result = importFolder (source, imported);
    else
    {
        PresetList presets;
        bool isBank = false;
        if (result = readFile (source, presets, isBank); result.wasOk())
            result = add (isBank ? source.getFileNameWithoutExtension() : presets.front().name, presets, isBank, imported, originalJson (source));
    }
    if (! moreToCome) rescan();
    return result;
}

juce::Result PresetLibrary::importFolder (const juce::File& folder, Imported& imported)
{
    if (folder == getUserFolder() || folder.isAChildOf (getUserFolder())) return juce::Result::fail ("These presets are already here.");

    std::vector<juce::File> files;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
        if (const auto file = entry.getFile(); canImport (file.getFullPathName()) && ! file.getFileName().startsWithChar ('.') && ! file.isAChildOf (getUserFolder())) files.push_back (file);
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; });

    struct Singles { PresetList presets; juce::Array<juce::var> items; };
    std::map<juce::String, Singles> singles; // by the name of their future bank
    for (const auto& file : files)
    {
        PresetList presets;
        bool isBank = false;
        if (readFile (file, presets, isBank).failed()) { ++imported.skipped; continue; }
        if (isBank)
        {
            if (const auto r = add (file.getFileNameWithoutExtension(), presets, true, imported, originalJson (file)); r.failed()) return r;
            continue;
        }
        // "Pack", "Pack - Basses", "Pack - Basses - Deep"
        const auto parent = file.getParentDirectory();
        auto title = withWholeLetters (folder.getFileName());
        if (parent != folder) title << " - " << parent.getRelativePathFrom (folder).replace (juce::File::getSeparatorString(), " - ");
        auto& bank = singles[title];
        const auto json = originalJson (file);
        bank.items.add (json.isVoid() ? toJson (presets.front()) : json);
        bank.presets.push_back (std::move (presets.front()));
    }
    for (const auto& [title, bank] : singles)
        if (const auto r = add (title, bank.presets, true, imported, bankToJson (title, bank.items)); r.failed()) return r;

    return imported.count > 0 ? juce::Result::ok() : juce::Result::fail ("There are no presets in " + folder.getFileName());
}

} // namespace miguelo
