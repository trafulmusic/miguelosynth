// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "PresetManager.h"

#include "RandomPatch.h"
#include "TextFile.h"

#include <tuple>

namespace miguelo
{
namespace
{

PresetInfo initPreset()
{
    PresetInfo p;
    p.name = "Init";
    getDefaultValues (p.values.data());
    return p;
}

bool sameValue (const ParamInfo& p, float a, float b)
{
    return std::fabs (valueToNormalised (p, a) - valueToNormalised (p, b)) < 1.0e-3f;
}

bool samePatch (const PresetManager::Values& a, const PresetManager::Values& b)
{
    for (int i = 0; i < kNumParams; ++i)
        if (paramInfo (i).inPreset && ! sameValue (paramInfo (i), a[(size_t) i], b[(size_t) i])) return false;
    return true;
}

/** Finds a preset again. Its file, its values and then how near it is tell apart those of the same name.
    One that has neither its values nor its place is another one. A session does not know the file. */
int findIn (const PresetList& list, const PresetInfo& wanted)
{
    int best = -1;
    std::tuple<bool, bool, int> bestMatch;
    for (int i = 0; i < (int) list.size(); ++i)
        if (const auto& p = list[(size_t) i]; p.isFactory == wanted.isFactory && p.name == wanted.name && p.bank == wanted.bank)
        {
            const std::tuple match { p.file == wanted.file, samePatch (p.values, wanted.values), -std::abs (p.slot - wanted.slot) };
            const bool isItsPlace = (p.file == wanted.file || wanted.file == juce::File()) && p.slot == wanted.slot;
            if ((std::get<1> (match) || isItsPlace) && (best < 0 || match > bestMatch))
            {
                best = i;
                bestMatch = match;
            }
        }
    return best;
}

} // namespace

//==============================================================================
PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state, juce::UndoManager& um, std::function<float()> readModWheel, std::function<void (float)> moveModWheel,
                              std::function<bool (int)> hasMovedSince)
    : apvts (state), undoManager (um), readWheel (std::move (readModWheel)), moveWheel (std::move (moveModWheel)), isNewer (std::move (hasMovedSince)),
      loaded (initPreset()), other { loaded, false, loaded.values }
{
    library->addChangeListener (this);
    for (const auto& info : paramTable())
        apvts.addParameterListener (juce::String (info.id), this);
}

PresetManager::~PresetManager()
{
    for (const auto& info : paramTable())
        apvts.removeParameterListener (juce::String (info.id), this);
    library->removeChangeListener (this);
}

//==============================================================================
const PresetList& PresetManager::getList() const
{
    if (list == nullptr)
    {
        auto presets = library->getPresets();
        const juce::ScopedLock sl (lock); // the program names are asked for on any thread
        list = std::move (presets);
    }
    return *list;
}

void PresetManager::refreshList()
{
    if (list == nullptr) return; // nobody has looked at it yet
    {
        auto latest = library->getPresets();
        const juce::ScopedLock sl (lock);
        if (std::exchange (list, latest) == latest) return;
    }
    indexIsStale = true;
    if (const int index = getCurrentIndex(); index >= 0) // it may have moved within its bank
    {
        const juce::ScopedLock sl (lock);
        place.number = loaded.number = getPreset (index).number;
    }
    ++namesVersion;
    sendChangeMessage();
}

void PresetManager::rescanUserFolder()
{
    getList();
    library->rescan();
    refreshList();
}

void PresetManager::rescanFavourites()
{
    library->rescanFavourites();
    refreshList();
}

int PresetManager::getCurrentIndex() const
{
    const auto& presets = getList();
    if (indexIsStale.exchange (false))
    {
        const juce::ScopedLock sl (lock);
        currentIndex = listed ? findIn (presets, loaded) : -1;
    }
    return currentIndex;
}

int PresetManager::find (const PresetInfo& p) const { return findIn (getList(), p); }

PresetInfo PresetManager::getCurrent() const
{
    const juce::ScopedLock sl (lock);
    return loaded;
}

void PresetManager::setCurrent (PresetInfo p, bool isListed)
{
    {
        const juce::ScopedLock sl (lock);
        loaded = std::move (p);
        listed = isListed;
        modified = false;
        indexIsStale = true;
        if (listed && loaded.number > 0) place = { loaded.isFactory, loaded.bank, loaded.number };
    }
    parametersTouched.store (true); // undo, A/B and sessions bring values of their own: the next update() works out the modified flag
    ++loadCount;
    ++namesVersion;
    sendChangeMessage();
}

//==============================================================================
PresetManager::Values PresetManager::captureCurrent() const
{
    Values v {};
    for (int i = 0; i < kNumParams; ++i)
    {
        const auto& param = *apvts.getParameter (juce::String (paramInfo (i).id));
        v[(size_t) i] = param.convertFrom0to1 (param.getValue());
    }
    return v;
}

std::vector<std::pair<int, float>> PresetManager::getLockedValues() const
{
    std::vector<std::pair<int, float>> kept;
    if (locks.count() == 0) return kept;
    const auto now = captureCurrent();
    for (int i = 0; i < kNumParams; ++i)
        if (locks.isLocked (i)) kept.emplace_back (i, now[(size_t) i]);
    return kept;
}

void PresetManager::setLocked (const std::vector<int>& params, bool shouldBeLocked)
{
    for (const int i : params) locks.set (i, shouldBeLocked);
    parametersTouched.store (true); // whether it is modified may look different now
    sendChangeMessage();
    if (onLocksChanged) onLocksChanged();
}

bool PresetManager::doLocksChangeSound() const
{
    const auto preset = getCurrent();
    const auto kept = getLockedValues();
    return std::any_of (kept.begin(), kept.end(), [&preset] (const auto& k) { return ! sameValue (paramInfo (k.first), k.second, preset.values[(size_t) k.first]); });
}

PresetInfo PresetManager::describeCurrent() const
{
    auto p = getCurrent();
    p.values = captureCurrent();
    p.modWheel = PresetLibrary::usesModWheel (p.values) ? std::optional (readWheel()) : std::nullopt;
    return p;
}

void PresetManager::apply (const Values& values, const juce::String& undoName)
{
    struct SetAll : juce::UndoableAction
    {
        SetAll (PresetManager& m, const Values& a, const Values& b) : manager (m), before (a), after (b) {}
        bool perform() override { manager.setParameters (after); return true; }
        bool undo() override    { manager.setParameters (before); return true; }
        PresetManager& manager;
        const Values before, after;
    };
    undoManager.beginNewTransaction (undoName);
    undoManager.perform (new SetAll (*this, captureCurrent(), values));
}

void PresetManager::setParameters (const Values& values)
{
    applying.store (juce::Thread::getCurrentThreadId());

    for (int i = 0; i < kNumParams; ++i)
    {
        const auto& info = paramInfo (i);
        if (! info.inPreset || isNewer (i) || (leavesLocked && locks.isLocked (i))) continue;

        // What stays as it is stays out of the automation that a host may be recording
        auto& param = *apvts.getParameter (juce::String (info.id));
        if (const float value = values[(size_t) i]; ! juce::exactlyEqual (param.convertFrom0to1 (param.getValue()), value))
            if (const float position = param.convertTo0to1 (value); ! juce::exactlyEqual (param.getValue(), position))
                param.setValueNotifyingHost (position);
    }

    applying.store (nullptr);
}

void PresetManager::use (PresetInfo p, bool isListed, const juce::String& undoName)
{
    struct Change : juce::UndoableAction
    {
        struct Side { PresetInfo preset; bool isListed; };
        PresetManager& manager;
        const Side before, after;

        Change (PresetManager& m, Side a, Side b) : manager (m), before (std::move (a)), after (std::move (b)) {}
        bool perform() override { manager.setCurrent (after.preset, after.isListed); manager.placeWheel (after.preset); return true; }
        bool undo() override    { manager.setCurrent (before.preset, before.isListed); manager.placeWheel (before.preset); return true; }
    };

    auto values = p.values;
    locks.keep (captureCurrent().data(), values.data());
    {
        const juce::ScopedValueSetter<bool> isNewSound (leavesLocked, true); // the host may be moving what is locked at this moment
        apply (values, undoName);
    }
    undoManager.perform (new Change (*this, { getCurrent(), listed }, { std::move (p), isListed }));
    undoManager.beginNewTransaction(); // what a switch or a controller changes from now on is another step
}

void PresetManager::load (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPresets())) return;

    const auto p = getPreset (index);
    use (p, true, "Load " + p.name);
    currentIndex = index;
    indexIsStale = false;
}

void PresetManager::placeWheel (const PresetInfo& p)
{
    // A preset that moved the wheel does not leave it there for the next one
    if (p.modWheel.has_value() || wheelMoved) moveWheel (p.modWheel.value_or (0.0f));
    wheelMoved = p.modWheel.has_value();
}

void PresetManager::loadNext()
{
    if (getNumPresets() > 0) load ((getCurrentIndex() + 1) % getNumPresets());
}

void PresetManager::loadPrevious()
{
    if (getNumPresets() > 0) load (getCurrentIndex() <= 0 ? getNumPresets() - 1 : getCurrentIndex() - 1);
}

//==============================================================================
int PresetManager::findProgram (const PresetList& presets, int program) const
{
    const juce::ScopedLock sl (lock);
    const int number = (place.number - 1) / kNumPrograms * kNumPrograms + program + 1;
    for (size_t i = 0; i < presets.size(); ++i)
        if (const auto& p = presets[i]; p.number == number && p.isFactory == place.isFactory && p.bank == place.bank) return (int) i;
    return -1;
}

int PresetManager::getCurrentProgram() const
{
    const juce::ScopedLock sl (lock);
    return (place.number - 1) % kNumPrograms;
}

int PresetManager::getNumPrograms() const
{
    int n = 0;
    while (n < kNumPrograms && getProgramName (n).isNotEmpty()) ++n;
    return n;
}

juce::String PresetManager::getProgramName (int program) const
{
    std::shared_ptr<const PresetList> presets;
    bool isFactory = true;
    {
        const juce::ScopedLock sl (lock);
        presets = list;
        isFactory = place.isFactory;
    }
    if (! juce::isPositiveAndBelow (program, kNumPrograms)) return {};
    if (presets == nullptr && ! isFactory && ! juce::MessageManager::existsAndIsCurrentThread()) return {}; // not the time to read files

    const auto& source = isFactory ? PresetLibrary::getFactoryPresets() : presets != nullptr ? *presets : getList();
    const int index = findProgram (source, program);
    return index >= 0 ? source[(size_t) index].name : juce::String();
}

juce::StringArray PresetManager::getProgramNames() const
{
    const auto here = [this] { const juce::ScopedLock sl (lock); return place; }();
    juce::StringArray names;
    for (const auto& p : here.isFactory ? PresetLibrary::getFactoryPresets() : getList())
        if (p.isFactory == here.isFactory && p.bank == here.bank && (p.number - 1) / kNumPrograms == (here.number - 1) / kNumPrograms) names.add (p.name);
    return names;
}

std::optional<bool> PresetManager::getProgramValues (int program, Values& values, std::optional<float>& modWheel) const
{
    std::shared_ptr<const PresetList> presets;
    bool isFactory = true;
    {
        const juce::ScopedLock sl (lock);
        presets = list;
        isFactory = place.isFactory;
    }
    if (! juce::isPositiveAndBelow (program, kNumPrograms)) return false;
    if (! isFactory && presets == nullptr) return {};
    const auto& source = isFactory ? PresetLibrary::getFactoryPresets() : *presets;
    const int index = findProgram (source, program);
    if (index < 0) return false;
    const auto& p = source[(size_t) index];
    values = p.values;
    modWheel = p.modWheel;
    return true;
}

void PresetManager::loadProgram (int program)
{
    if (juce::isPositiveAndBelow (program, kNumPrograms)) load (findProgram (getList(), program));
}

void PresetManager::loadFactoryPreset (int index)
{
    const auto& presets = PresetLibrary::getFactoryPresets();
    if (juce::isPositiveAndBelow (index, (int) presets.size())) use (presets[(size_t) index], true, "Load " + presets[(size_t) index].name);
}

void PresetManager::loadFile (const juce::File& file)
{
    for (int i = 0; i < getNumPresets(); ++i)
        if (getPreset (i).file == file) { load (i); return; }
}

//==============================================================================
void PresetManager::initPatch()
{
    use (initPreset(), false, "Init patch");
}

void PresetManager::revert()
{
    const auto original = getCurrent();
    use (original, listed, "Revert " + original.name);
}

void PresetManager::randomise (bool everything)
{
    Rng rng;
    rng.seed ((uint32_t) juce::Random::getSystemRandom().nextInt());
    PresetInfo p;
    p.name = "Random Banana";
    p.values = everything ? wildPatch (rng, captureCurrent(), getLockedValues()) : randomPatch (rng, getLockedValues());
    use (std::move (p), false, "Randomise");
}

//==============================================================================
void PresetManager::copyToClipboard() const
{
    juce::SystemClipboard::copyTextToClipboard (PresetLibrary::toText (PresetLibrary::toJson (describeCurrent())));
}

std::optional<PresetInfo> PresetManager::readClipboard()
{
    PresetInfo p;
    return PresetLibrary::fromJson (juce::JSON::parse (juce::SystemClipboard::getTextFromClipboard()), p) ? std::optional (std::move (p)) : std::nullopt;
}

bool PresetManager::pasteFromClipboard()
{
    auto p = readClipboard();
    if (p.has_value()) use (std::move (*p), false, "Paste patch");
    return p.has_value();
}

void PresetManager::copyToClipboard (int index) const
{
    if (juce::isPositiveAndBelow (index, getNumPresets()))
        juce::SystemClipboard::copyTextToClipboard (PresetLibrary::toText (PresetLibrary::toJson (getPreset (index))));
}

juce::Result PresetManager::paste (PresetInfo sound, int index, bool replace)
{
    if (! juce::isPositiveAndBelow (index, getNumPresets()) || getPreset (index).isFactory) return juce::Result::fail ("The factory bank stays as it is.");

    const auto there = getPreset (index);
    auto result = juce::Result::ok();
    if (there.isInBankFile)
        result = library->paste (sound, there, replace);
    else
    {
        const auto name = sound.name;
        const auto& presets = getList();
        auto isTaken = [&] { return std::any_of (presets.begin(), presets.end(), [&] (const PresetInfo& p) { return ! p.isFactory && p.bank == there.bank && p.name == sound.name; }); };
        for (int n = 2; isTaken(); ++n)
        {
            const auto number = " (" + juce::String (n) + ")";
            sound.name = name.substring (0, 64 - number.length()).trimEnd() + number; // names are read up to there
        }
        sound.bank = there.bank;
        result = library->save (sound, false);
    }
    refreshList();
    return result;
}

juce::Result PresetManager::renamePreset (int index, const juce::String& name)
{
    if (! juce::isPositiveAndBelow (index, getNumPresets())) return juce::Result::fail ("There is no such preset.");
    const bool isCurrent = index == getCurrentIndex();
    auto p = getPreset (index);
    const auto result = library->rename (p, name.trim().substring (0, 64)); // as they are read
    if (isCurrent && result.wasOk())
    {
        const juce::ScopedLock sl (lock);
        loaded.name = p.name;
        loaded.file = p.file;
        indexIsStale = true;
    }
    refreshList();
    return result;
}

juce::Result PresetManager::saveUserPreset (const juce::String& name, const juce::String& category, const juce::String& author,
                                            const juce::String& comment, const juce::String& bank, bool overwrite)
{
    auto p = describeCurrent();
    p.name = name.trim().substring (0, 64); // as they are read
    p.category = category.isEmpty() ? juce::String ("User") : category;
    p.author = author;
    p.comment = comment;
    p.bank = bank;
    p.isFactory = false;

    if (const int i = getCurrentIndex(); i >= 0) // a session does not know the file, and the place in a bank may have changed
    {
        p.file = getPreset (i).file;
        p.slot = getPreset (i).slot;
    }
    if (const auto r = library->save (p, overwrite); r.failed()) return r;
    refreshList();
    const int index = find (p);
    p.number = index >= 0 ? getPreset (index).number : 0;
    setCurrent (std::move (p), true);
    return juce::Result::ok();
}

juce::Result PresetManager::deletePreset (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPresets())) return juce::Result::fail ("There is no such preset.");
    const bool wasCurrent = index == getCurrentIndex();
    const auto result = library->remove (PresetInfo (getPreset (index)));
    if (wasCurrent && result.wasOk())
    {
        const juce::ScopedLock sl (lock);
        listed = false; // another one of this name does not take its place
        indexIsStale = true;
    }
    refreshList();
    return result;
}

juce::Result PresetManager::setFavourite (int index, bool isFavourite)
{
    if (! juce::isPositiveAndBelow (index, getNumPresets())) return juce::Result::fail ("There is no such preset.");
    const auto result = library->setFavourite (getPreset (index), isFavourite);
    refreshList();
    return result;
}

juce::Result PresetManager::deleteBank (const juce::String& name)
{
    getList();
    const auto result = library->removeBank (name);
    refreshList();
    return result;
}

juce::Result PresetManager::importFile (const juce::File& file, PresetLibrary::Imported& imported, bool moreToCome)
{
    getList();
    const auto result = library->importFile (file, imported, moreToCome);
    if (moreToCome) return result;
    refreshList();
    if (result.wasOk() && ! imported.file.hasFileExtension ("miguelobank")) loadFile (imported.file);
    return result;
}

juce::Result PresetManager::exportPreset (const juce::File& file) const
{
    auto p = describeCurrent();
    if (p.category.isEmpty()) p.category = "User";
    return writeTextFile (file, PresetLibrary::toText (PresetLibrary::toJson (p)));
}

//==============================================================================
void PresetManager::toggleAB()
{
    struct Switch : juce::UndoableAction
    {
        PresetManager& manager;
        const Side before, after;
        Switch (PresetManager& m, Side a, Side b) : manager (m), before (std::move (a)), after (std::move (b)) {}
        bool perform() override { manager.showOther (after, before); return true; }
        bool undo() override    { manager.showOther (before, after); return true; }
    };
    const Side before { getCurrent(), listed, captureCurrent() }, after = other;
    apply (after.values, showingB ? "Switch to A" : "Switch to B");
    undoManager.perform (new Switch (*this, before, after));
    undoManager.beginNewTransaction();
}

void PresetManager::showOther (const Side& shown, const Side& hidden)
{
    other = hidden;
    showingB = ! showingB;
    setCurrent (shown.preset, shown.isListed);
    placeWheel (shown.preset);
}

void PresetManager::copyActiveToOther()
{
    other = { getCurrent(), listed, captureCurrent() };
    sendChangeMessage();
}

//==============================================================================
juce::ValueTree PresetManager::toState() const
{
    const juce::ScopedLock sl (lock);
    juce::ValueTree t ("Preset");
    t.setProperty ("name", loaded.name, nullptr);
    t.setProperty ("category", loaded.category, nullptr);
    t.setProperty ("author", loaded.author, nullptr);
    t.setProperty ("comment", loaded.comment, nullptr);
    t.setProperty ("listed", listed, nullptr);
    t.setProperty ("factory", loaded.isFactory, nullptr);
    t.setProperty ("bank", loaded.bank, nullptr);
    t.setProperty ("slot", loaded.slot, nullptr);
    t.setProperty ("number", place.number, nullptr);
    if (loaded.modWheel.has_value()) t.setProperty ("wheel", *loaded.modWheel, nullptr);
    if (locks.count() > 0) t.setProperty ("locks", locks.toText(), nullptr);
    if (! samePatch (captureCurrent(), loaded.values)) // for Revert, also where the preset is not installed
        t.setProperty ("original", PresetLibrary::toText (PresetLibrary::toJson (loaded), true), nullptr);
    return t;
}

void PresetManager::fromState (const juce::ValueTree& t)
{
    PresetInfo p;
    const auto original = t.getProperty ("original", "").toString();
    if (original.isEmpty() || ! PresetLibrary::fromJson (juce::JSON::parse (original), p)) p.values = captureCurrent();
    p.name = t.getProperty ("name", "Init").toString();
    p.category = t.getProperty ("category", "").toString();
    p.author = t.getProperty ("author", "").toString();
    p.comment = t.getProperty ("comment", "").toString();
    p.isFactory = t.getProperty ("factory", false);
    p.bank = t.getProperty ("bank", "").toString();
    p.slot = t.getProperty ("slot", 0);
    if (t.hasProperty ("wheel")) p.modWheel = juce::jlimit (0.0f, 1.0f, (float) t.getProperty ("wheel"));
    locks.fromText (t.getProperty ("locks", "").toString());
    const bool isListed = t.getProperty ("listed", false);
    const int number = juce::jmax (1, (int) t.getProperty ("number", 1));
    p.number = isListed ? number : 0;
    {
        const juce::ScopedLock sl (lock);
        place = { true, {}, (number - 1) % kNumPrograms + 1 }; // hosts expect the program they have seen before
        wheelMoved = p.modWheel.has_value(); // the session puts the wheel where it was, and the next preset takes it back
    }
    setCurrent (std::move (p), isListed);
}

void PresetManager::parameterChanged (const juce::String&, float)
{
    if (! isApplying())
        parametersTouched.store (true, std::memory_order_relaxed);
}

void PresetManager::update()
{
    if (! parametersTouched.exchange (false)) return;

    const auto current = captureCurrent();
    {
        const juce::ScopedLock sl (lock);
        auto wouldBe = loaded.values; // if it were loaded again
        locks.keep (current.data(), wouldBe.data());
        const bool differs = ! samePatch (current, wouldBe);
        if (std::exchange (modified, differs) == differs) return;
    }
    sendChangeMessage();
}

} // namespace miguelo
