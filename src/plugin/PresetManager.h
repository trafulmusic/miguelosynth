// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the current preset of one plugin instance: loading, comparing, saving, session state.
#pragma once

#include "ParamLocks.h"
#include "PresetLibrary.h"

namespace miguelo
{

/** Change messages are sent when the list, the current preset or the modified flag change.
    Everything runs on the message thread except toState() / fromState(), which hosts may call from
    any thread; the lock protects what they share, and they never touch the library. */
class PresetManager : public juce::ChangeBroadcaster,
                      private juce::ChangeListener,
                      private juce::AudioProcessorValueTreeState::Listener
{
public:
    using Values = std::array<float, (size_t) kNumParams>;

    /** The first two functions read and move the synth's modulation wheel, 0 to 1. The last one says whether a parameter stays where it is
        while a program is loaded, as the host has moved it since. */
    PresetManager (juce::AudioProcessorValueTreeState&, juce::UndoManager&, std::function<float()> readModWheel, std::function<void (float)> moveModWheel,
                   std::function<bool (int param)> hasMovedSince);
    ~PresetManager() override;

    //==== Browsing. The list is only read from disk when somebody asks for it.
    int getNumPresets() const                        { return (int) getList().size(); }
    const PresetInfo& getPreset (int index) const    { return getList()[(size_t) index]; }
    int getCurrentIndex() const;                     // -1 = none (Init, or a sound that is not in the list)
    int find (const PresetInfo&) const;              // where a preset of the list is now, -1 = gone
    PresetInfo getCurrent() const;                   // as it was loaded
    bool isModified() const                          { return modified; }

    /** Refreshes the modified flag after parameter changes. Called by the processor's timer:
        automation arrives on the audio thread, which must not post messages itself. What is locked does not
        count: another preset would not change it either. */
    void update();

    void load (int index);
    void loadNext();
    void loadPrevious();
    void rescanUserFolder();
    void rescanFavourites();

    //==== Programs, as MIDI and hosts call them: the presets in the bank of the current one. Banks with more than
    //==== 128 presets have several pages, and the current preset is always on the current page.
    static constexpr int kNumPrograms = 128;
    int getNumPrograms() const;                      // on this page. These three from any thread
    int getCurrentProgram() const;                   // what is not in the list leaves it as it was
    juce::String getProgramName (int program) const;
    juce::StringArray getProgramNames() const;       // of this page
    int getNamesVersion() const noexcept             { return namesVersion.load(); } // grows when they may be others
    void loadProgram (int program);
    /** For exports, which cannot wait for the message thread. False if there is no such program, and nothing if nobody has read its bank yet. */
    std::optional<bool> getProgramValues (int program, Values&, std::optional<float>& modWheel) const;
    /** The current preset has moved the wheel, and does not leave it there for the next one. */
    bool hasMovedWheel() const noexcept              { return wheelMoved.load(); }
    /** The factory's presets are there without reading anything from disk. */
    void loadFactoryPreset (int index);
    /** Counts how often another preset has taken over. */
    int getLoadCount() const noexcept                { return loadCount.load (std::memory_order_acquire); }
    /** True on the thread that is moving the parameters for a preset: so their listeners can tell this from automation. */
    bool isApplying() const noexcept                 { return applying.load (std::memory_order_relaxed) == juce::Thread::getCurrentThreadId(); }

    //==== Editing
    void initPatch();
    void revert();                                   // back to the preset as it was loaded
    void randomise (bool everything);                // a patch that makes sense, or really any
    void copyToClipboard() const;                    // the whole patch, as JSON text
    static std::optional<PresetInfo> readClipboard(); // nothing if there is no preset in it
    bool pasteFromClipboard();

    /** Saves the sound of now, into a bank of the user or, with an empty name, among the single presets. */
    juce::Result saveUserPreset (const juce::String& name, const juce::String& category, const juce::String& author,
                                 const juce::String& comment, const juce::String& bank, bool overwrite);
    //==== What one can do with a preset in the list without loading it
    void copyToClipboard (int index) const;
    /** Puts a sound into a bank file, before this preset or in its place. Next to a single one it becomes a new one. */
    juce::Result paste (PresetInfo sound, int index, bool replace);
    juce::Result renamePreset (int index, const juce::String& name);
    juce::Result deletePreset (int index);
    juce::Result setFavourite (int index, bool isFavourite); // for all instances
    juce::Result deleteBank (const juce::String& name);
    /** Any file the library can import. A single preset is also loaded. */
    juce::Result importFile (const juce::File&, PresetLibrary::Imported&, bool moreToCome = false);
    juce::Result exportPreset (const juce::File&) const;

    //==== Locked parameters keep their value whatever sound comes: presets, programs, Init, Revert, Randomise, paste. Undo and A/B
    //==== bring back exactly what was there.
    const ParamLocks& getLocks() const noexcept      { return locks; }
    void setLocked (const std::vector<int>& params, bool shouldBeLocked);
    std::function<void()> onLocksChanged;            // not when a session brings its own
    bool doLocksChangeSound() const;                 // something that is locked is not as in the current preset

    //==== A/B compare
    void toggleAB();
    bool isShowingB() const                          { return showingB; }
    void copyActiveToOther();

    //==== Session state: remembers the preset next to the parameter values, on any computer
    juce::ValueTree toState() const;
    void fromState (const juce::ValueTree&);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refreshList(); }
    void parameterChanged (const juce::String&, float) override;

    const PresetList& getList() const;
    void refreshList();
    int findProgram (const PresetList&, int program) const;
    void setCurrent (PresetInfo, bool isListed);
    /** Values and preset in one step to undo. */
    void use (PresetInfo, bool isListed, const juce::String& undoName);
    void apply (const Values&, const juce::String& undoName);
    void setParameters (const Values&);
    void loadFile (const juce::File&);
    Values captureCurrent() const;
    std::vector<std::pair<int, float>> getLockedValues() const;
    void placeWheel (const PresetInfo&);

    /** One of the two sounds of A/B: what was loaded there, and what became of it. */
    struct Side { PresetInfo preset; bool isListed = false; Values values {}; };
    void showOther (const Side& shown, const Side& hidden);
    PresetInfo describeCurrent() const;              // as loaded, with the values and the wheel of now

    juce::AudioProcessorValueTreeState& apvts;
    juce::UndoManager& undoManager;
    const std::function<float()> readWheel;
    const std::function<void (float)> moveWheel;
    const std::function<bool (int)> isNewer;
    const juce::SharedResourcePointer<PresetLibrary> library;

    mutable std::shared_ptr<const PresetList> list;  // this instance's view, null until needed
    mutable int currentIndex = -1;                   // looked up when needed
    mutable std::atomic<bool> indexIsStale { true };

    /** Where in the list the last preset came from: what programs count from. */
    struct Place { bool isFactory = true; juce::String bank; int number = 1; };

    PresetInfo loaded;                               // the current preset as it was loaded
    bool listed = false;                             // ... from the list
    Place place;
    std::atomic<int> loadCount { 0 }, namesVersion { 0 };
    ParamLocks locks;
    Side other;                                      // the one that A/B switches to
    bool showingB = false, modified = false, leavesLocked = false;
    std::atomic<juce::Thread::ThreadID> applying { nullptr };
    std::atomic<bool> parametersTouched { false }, wheelMoved { false };
    juce::CriticalSection lock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetManager)
};

} // namespace miguelo
