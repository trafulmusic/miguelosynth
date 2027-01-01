// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Favourites.h"

#include "PresetLibrary.h"
#include "TextFile.h"

#include <algorithm>
#include <map>

namespace miguelo
{

static juce::File favouritesFile() { return PresetLibrary::getUserFolder().getSiblingFile ("favourites.json"); }

/** Also in the JSON, where everything else stays. */
void Favourites::Entry::place (const juce::File& newFile, const juce::String& newName, int newWhich)
{
    file = newFile;
    name = newName;
    which = newWhich;
    auto& object = *json.getDynamicObject();
    object.setProperty ("name", name);
    if (file != juce::File()) object.setProperty ("file", file.getRelativePathFrom (PresetLibrary::getUserFolder()).replaceCharacter (juce::File::getSeparatorChar(), '/'));
    if (which > 0) object.setProperty ("which", which);
    else           object.removeProperty ("which");
}

juce::Result Favourites::load()
{
    juce::var json;
    if (const auto r = readJsonFile (favouritesFile(), json); r.failed()) return r;
    if (json.isVoid())
    {
        auto object = std::make_unique<juce::DynamicObject>();
        object->setProperty ("format", "miguelo-favourites");
        object->setProperty ("version", 1);
        json = object.release();
    }
    root = json;
    entries.clear();
    if (const auto* presets = root.getProperty ("presets", {}).getArray())
        for (const auto& p : *presets)
        {
            const auto path = p.getProperty ("file", "").toString().replaceCharacter ('/', juce::File::getSeparatorChar());
            const auto file = path.isEmpty() ? juce::File() // getChildFile() would take "~Foo" for somebody's home
                                             : juce::File::createFileWithoutCheckingPath (PresetLibrary::getUserFolder().getFullPathName() + juce::File::getSeparatorString() + path);
            entries.push_back ({ p, file, p.getProperty ("name", "").toString(), p.getProperty ("which", 0) });
        }
    return juce::Result::ok();
}

juce::Result Favourites::save()
{
    juce::Array<juce::var> presets;
    for (const auto& e : entries) presets.add (e.json);
    root.getDynamicObject()->setProperty ("presets", presets);
    return writeTextFile (favouritesFile(), PresetLibrary::toText (root));
}

juce::Result Favourites::check()
{
    const auto r = load();
    return r.wasOk() ? save() : r;
}

std::vector<bool> Favourites::find (const PresetList& list)
{
    const bool isRead = load().wasOk();
    struct Wanted { Entry* entry; int seen = 0, namesakes = 0; size_t namesake = 0; bool isThere = false; };
    std::multimap<juce::String, Wanted> wanted;
    for (auto& e : entries) wanted.emplace (e.name, Wanted { &e });

    std::vector<bool> found (list.size());
    for (size_t i = 0; i < list.size(); ++i)
        for (auto [it, last] = wanted.equal_range (list[i].name); it != last; ++it)
        {
            auto& w = it->second;
            if (w.entry->file == list[i].file && w.seen++ == w.entry->which) found[i] = w.isThere = true;
            if (! list[i].isFactory) { ++w.namesakes; w.namesake = i; }
        }

    // People sort their files into folders and rename them. If one is gone, the only sound of that name must be it
    bool hasMoved = false;
    for (auto& [name, w] : wanted)
        if (! w.isThere && w.namesakes == 1 && w.entry->file != juce::File() && ! w.entry->file.existsAsFile())
        {
            w.entry->place (list[w.namesake].file, name, 0);
            found[w.namesake] = hasMoved = true;
        }
    if (hasMoved && isRead) save(); // at once, for the next change in the plug-in may be to this sound
    return found;
}

juce::Result Favourites::set (const PresetList& list, const PresetInfo& preset, bool isFavourite)
{
    if (const auto r = load(); r.failed()) return r;
    const auto which = (int) std::count_if (list.begin(), list.end(), [&] (const PresetInfo& p) { return p.name == preset.name && p.file == preset.file && p.slot < preset.slot; });
    const auto isIt = [&] (const Entry& e) { return e.name == preset.name && e.file == preset.file && e.which == which; };
    if (std::any_of (entries.begin(), entries.end(), isIt) == isFavourite) return juce::Result::ok();

    if (isFavourite)
    {
        auto& e = entries.emplace_back();
        e.json = new juce::DynamicObject();
        e.place (preset.file, preset.name, which);
    }
    else
        std::erase_if (entries, isIt);
    return save();
}

void Favourites::follow (const juce::File& fileBefore, const std::vector<Sound>& before, const juce::File& fileNow, const std::vector<Sound>& now)
{
    if (load().failed()) return;
    bool changed = false;
    for (size_t i = entries.size(); i-- > 0;)
    {
        auto& e = entries[i];
        if (e.file != fileBefore) continue;
        size_t place = 0;
        for (int seen = 0; place < before.size(); ++place)
            if (before[place].name == e.name && seen++ == e.which) break;
        if (place == before.size()) continue; // it was missing already

        auto it = std::find_if (now.begin(), now.end(), [&] (const Sound& s) { return s.json.getObject() == before[place].json.getObject(); });
        if (it == now.end() && now.size() == before.size() && now[place].name == e.name) it = now.begin() + (std::ptrdiff_t) place; // replaced by a new version of it
        if (it == now.end())
        {
            entries.erase (entries.begin() + (std::ptrdiff_t) i);
            changed = true;
            continue;
        }
        const auto which = (int) std::count_if (now.begin(), it, [&] (const Sound& s) { return s.name == it->name; });
        if (fileNow == e.file && it->name == e.name && which == e.which) continue;
        e.place (fileNow, it->name, which);
        changed = true;
    }
    if (changed) save();
}

void Favourites::forget (const juce::File& file)
{
    if (load().wasOk() && std::erase_if (entries, [&] (const Entry& e) { return e.file == file; }) > 0) save();
}

} // namespace miguelo
