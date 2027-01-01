// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the JUCE AudioProcessor: glue between host, engine, presets and GUI.
#pragma once

#include "HostAutomation.h"
#include "HostEcho.h"
#include "MidiMap.h"
#include "PresetManager.h"
#include "Vst3Programs.h"
#include "engine/Engine.h"
#include "engine/Params.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

namespace miguelo
{

/** The settings of a copied module (oscillator, filter, effect...). All instances share them. */
struct BlockClipboard
{
    juce::String kind;
    std::vector<float> values;
};

class MigueloProcessor : public juce::AudioProcessor,
                         private juce::Timer,
                         private juce::AudioProcessorParameter::Listener
{
public:
    /** Starts with one of the factory's presets, or else with the Init patch. */
    explicit MigueloProcessor (int factoryPreset = -1);
    ~MigueloProcessor() override;

    //==== GUI-facing API (message thread)
    juce::AudioProcessorValueTreeState& getState()        { return apvts; }
    juce::UndoManager&                  getUndoManager()  { return undoManager; }
    PresetManager&                      getPresets()      { return presets; }
    MidiMap&                            getMidiMap()      { return midiMap; }
    Telemetry&                          getTelemetry()    { return engine.telemetry(); }
    juce::MidiKeyboardState&            getKeyboardState() { return keyboardState; }
    BlockClipboard&                     getBlockClipboard() { return *blockClipboard; }

    /** The host parameter for an index of the engine's parameter table. */
    juce::RangedAudioParameter& getParam (int index) const { return *params[(size_t) index]; }
    float getValue (int index) const { return getParam (index).convertFrom0to1 (getParam (index).getValue()); }
    /** Sets a real (not normalised) value as one complete, undoable host gesture. */
    void setValue (int index, float realValue);
    /** Before the values of a connection that somebody makes by hand: so it comes in from nothing, also while a note sounds. */
    void bringIn (int amountParam) { engine.bringIn (amountParam); }

    /** On-screen wheels. Thread-safe; merged with incoming MIDI (last one wins). */
    void setPitchBendFromGui (float bipolar);
    void setModWheelFromGui (float value01);
    float getModWheel()        { return guiModWheelDirty.load() ? guiModWheel.load() : engine.telemetry().modWheel.load(); }

    /** Carries out what MIDI asked for on the audio thread. A timer calls this all the time. */
    void update();

    /** Whether an export has Ultra quality, no matter which one is chosen for playing. Kept with the session. On in new instances,
        but songs from before version 1.1 go on being exported as they were. */
    bool isExportUltra() const noexcept { return exportUltra.load(); }
    void setExportUltra (bool);

    /** Editor size (scale factor), kept with the session. 0 = never opened, the editor chooses. */
    std::atomic<float> editorScale { 0.0f };
    /** The user chose that size, and the host did not allow it while the window was open. */
    std::atomic<bool> editorScaleRefused { false };

    //==== juce::AudioProcessor
    const juce::String getName() const override { return JucePlugin_Name; }
    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    /** Silent, but keys, pedal and controllers are still followed: a key released meanwhile must not hang. */
    using juce::AudioProcessor::processBlockBypassed;
    void processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        processBlock (buffer, midi);
        buffer.clear();
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &vst3Programs; }
    /** Every point of the host's automation in the next block, in the host's order: see HostAutomation. After that, the wrapper moves the
        parameter, unless it is there already, or this has returned false: then the host has only given back an older value of it. */
    bool addAutomation (int param, int time, float position, bool isStep) noexcept;

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (WrapperType);
    void timerCallback() override { update(); }
    void parameterValueChanged (int index, float position) override;
    void parameterGestureChanged (int index, bool starts) override;
    void setAutomated (int param, float position, bool isSoundBeforeOver) noexcept;
    void readParameters() noexcept;
    void handleMidi (const juce::MidiMessage&);
    void playUntil (int end, float* left, float* right) noexcept;
    void countHiddenMoves() noexcept;
    void putNextSound() noexcept;
    void endSoundBefore() noexcept;
    void tellHostOfNewState();
    bool hasFixedPrograms() const;
    bool loadPendingProgram();
    bool isProgramToCome() const noexcept { return pendingProgram.load() >= 0 || programIsLoading.load(); }
    /** An export plays the latest program before it is loaded. But not one from the host's list, nor of a bank that nobody has read yet. */
    bool playsLatestProgram() const noexcept { return playsNextSound && (pendingProgram.load() >= kNotYet || automated[0].load() > kIsIgnored); }
    static constexpr int kFactoryProgram = 0x10000; // added to the number of a program that is the factory's in any case
    static constexpr int kNotYet = 0x20000;         // and to one that an export plays already, but may not load yet: see soundBeforeEnds
    static constexpr int kUpdatesPerSecond = 60;

   #if JUCE_LINUX || JUCE_BSD
    std::optional<juce::MessageManagerLock> messageThreadStands; // for the destructor; the first member is the last to go
   #endif
    juce::UndoManager undoManager { 30000, 200 };
    juce::AudioProcessorValueTreeState apvts;
    std::array<juce::RangedAudioParameter*, (size_t) kNumParams> params {};

    Engine engine;
    PresetManager presets;
    MidiMap midiMap;
    juce::MidiKeyboardState keyboardState;
    const juce::SharedResourcePointer<BlockClipboard> blockClipboard; // here, so that it outlives the window

    // Audio thread: every parameter as it was last read, normalised and real; and what the engine gets, with the MIDI controllers' latest moves
    std::array<float, (size_t) kNumParams> positions {}, values {}, snapshot {};
    // An export does not wait until a program is loaded. Until then it plays the next sound instead of what the parameters say, and on top
    // of it what has been automated since the program change: normalised, or one of these. Written on any thread. For now means that it is
    // where fromHost says until the latest program is loaded, which will be put over it
    static constexpr float kNotAutomated = -1.0f, kIsIgnored = -2.0f, kIsForNow = -3.0f;
    std::array<float, (size_t) kNumParams> nextSound {};
    std::array<std::atomic<float>, (size_t) kNumParams> automated {};
    // A curve often ends where the program changes, and many hosts say so only with their next step or block. So in an export the sound
    // before keeps for some milliseconds what is moving at that moment. In samples of the block, 0 = that is over
    int soundBeforeEnds = 0, samplesPerUpdate = 1;
    bool isProgramNew = false; // it came in this block
    std::array<int64_t, (size_t) kNumParams> movedAt {}; // by the host, in samples like the start of this block
    int64_t blockFrom = 0;
    std::array<std::atomic<float>, (size_t) kNumParams> fromHost {}; // where it has put each parameter last. Written on any thread
    std::array<float, (size_t) kNumParams> seenFromHost {};          // the same as the audio thread knows it
    HostEcho hostEcho;
    bool playsNextSound = false, nextSoundMovesWheel = false;
    bool isLoading = false; // a program, when this block started: what the parameters said then may be the sound before
    std::atomic<float> guiPitchBend { 0.0f }, guiModWheel { 0.0f };
    std::atomic<bool> guiPitchBendDirty { false }, guiModWheelDirty { false };
    std::atomic<bool> forgetHistory { false }; // a session was restored
    std::atomic<bool> exportUltra { true };
    std::atomic<bool> resetPending { false };
    std::array<float, (size_t) kNumParams> beforeGesture {};
    juce::uint32 lastMidiMove = 0;
    HostAutomation hostAutomation;
    size_t nextMove = 0; // of those of hostAutomation
    int playedTo = 0, lastCut = 0; // samples of the block. The cut is one for a jump
    bool isFirstBlock = true;      // since prepareToPlay() or a reset
    Vst3Programs vst3Programs { [this] (int index, int time, float position) { return addAutomation (index, time, position, false); } };
    std::atomic<int> pendingProgram { -1 };
    std::atomic<bool> programIsLoading { false };
    juce::WaitableEvent programLoaded;
    std::atomic<float> wheelSinceProgram { -1.0f }; // CC 1 since the last program change, -1 = none
    std::atomic<juce::uint32> lastUpdate { juce::Time::getMillisecondCounter() };
    std::atomic<int> reportedLoads { 0 }; // of presets, to the host
    int reportedNames = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MigueloProcessor)
};

} // namespace miguelo
