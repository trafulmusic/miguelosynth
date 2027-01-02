// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "PluginProcessor.h"

#include "gui/PluginEditor.h"

#if HAS_CLAP_JUCE_EXTENSIONS
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wunused-parameter")
JUCE_BEGIN_IGNORE_WARNINGS_MSVC (4100 4127 4244)
#include <clap-juce-extensions/clap-juce-extensions.h>
JUCE_END_IGNORE_WARNINGS_MSVC
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
#endif

namespace miguelo
{
namespace
{

/** How many steps a list has for the host. What a list has gained lies between the entries it had at first (see valueToHost()), so it takes
    twice as many. But an Audio Unit tells the host the product of position and steps, and LV2 lists the numbers themselves: both have to
    stay whole. */
int numStepsOf (const ParamInfo& p, juce::AudioProcessor::WrapperType format)
{
    const bool isAudioUnit = format == juce::AudioProcessor::wrapperType_AudioUnit || format == juce::AudioProcessor::wrapperType_AudioUnitv3;
    if (p.firstChoices == 0 || format == juce::AudioProcessor::wrapperType_LV2) return (int) (p.max - p.min) + 1;
    return isAudioUnit ? p.firstChoices : 2 * p.firstChoices - 1;
}

/** The host's view of one table entry: same range, texts and knob law as in the engine. */
class HostParameter final : public juce::RangedAudioParameter
{
public:
    /** The table is immutable and outlives every parameter. The number puts a parameter into its place in the list of an Audio Unit.
        Logic and GarageBand find their automation by that place: what a later version adds needs numbers above all of these. */
    HostParameter (const ParamInfo& p, juce::AudioProcessor::WrapperType format)
        : RangedAudioParameter ({ p.id, 1 + (int) (&p - paramTable().data()) }, p.name, juce::AudioProcessorParameterWithIDAttributes().withAutomatable (p.automatable)),
          info (p),
          numSteps (numStepsOf (p, format)),
          range (p.min, p.max,
                 [&p] (float, float, float n) { return hostToValue (p, snap (p, n)); },
                 [&p] (float, float, float v) { return snap (p, valueToHost (p, v)); },
                 [&p] (float, float, float v) { return sanitiseValue (p, v); }),
          position (getDefaultValue())
    {
    }

    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }
    float getValue() const override                              { return position.load (std::memory_order_relaxed); }
    void setValue (float n) override                             { position.store (snap (info, n), std::memory_order_relaxed); }
    float getDefaultValue() const override                       { return snap (info, valueToHost (info, info.def)); }

    juce::String getText (float n, int maximumLength) const override
    {
        const auto text = juce::String::fromUTF8 (valueToText (info, range.convertFrom0to1 (n)).c_str());
        return maximumLength > 0 ? text.substring (0, maximumLength) : text;
    }
    float getValueForText (const juce::String& text) const override { return convertTo0to1 (textToValue (info, text.toStdString())); }

    bool isDiscrete() const override                             { return info.type != ParamType::Float; }
    bool isBoolean() const override                              { return info.type == ParamType::Bool; }
    int getNumSteps() const override                             { return isDiscrete() ? numSteps : AudioProcessorParameter::getNumSteps(); }
    juce::StringArray getAllValueStrings() const override // LV2 lists them next to the numbers of the entries
    {
        juce::StringArray texts;
        for (float v = info.min; isDiscrete() && v <= info.max; v += 1.0f) texts.add (juce::String::fromUTF8 (valueToText (info, v).c_str()));
        return texts;
    }

private:
    /** Knobs have a million positions and lists one per entry. So a value that goes through a file or a
        text, with their rounding, comes back as exactly the same number. */
    static float snap (const ParamInfo& p, float n)
    {
        if (p.firstChoices > 0) return valueToHost (p, hostToValue (p, n));
        const float steps = p.type == ParamType::Float ? 1048576.0f : p.max - p.min;
        return std::round (juce::jlimit (0.0f, 1.0f, n) * steps) / steps;
    }

    const ParamInfo& info;
    const int numSteps;
    const juce::NormalisableRange<float> range;
    std::atomic<float> position;
};

} // namespace

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout MigueloProcessor::createLayout (WrapperType format)
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& info : paramTable()) layout.add (std::make_unique<HostParameter> (info, format));
    return layout;
}

MigueloProcessor::MigueloProcessor (int factoryPreset)
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MigueloSynth", createLayout (wrapperType)), // automation does not belong into the history, which is not made for several threads
      presets (apvts, undoManager, [this] { return getModWheel(); }, [this] (float position) { setModWheelFromGui (position); },
               [this] (int param) { return programIsLoading.load() && automated[(size_t) param].load() >= 0.0f; })
{
    for (int i = 0; i < kNumParams; ++i)
    {
        params[(size_t) i] = apvts.getParameter (juce::String (paramInfo (i).id));
        jassert (params[(size_t) i] != nullptr);
        params[(size_t) i]->sendValueChangedMessageToListeners (params[(size_t) i]->getValue()); // JUCE takes memory for the first of these
        params[(size_t) i]->addListener (this);
    }
    presets.onLocksChanged = [this] { tellHostOfNewState(); };
    presets.loadFactoryPreset (factoryPreset);
    undoManager.clearUndoHistory();
    reportedLoads = presets.getLoadCount();
    reportedNames = presets.getNamesVersion();
    vst3Programs.setNames (presets.getProgramNames());

    positions.fill (-1.0f); // none of them has been read
    for (auto& position : fromHost) position.store (-1.0f);
    seenFromHost.fill (-1.0f);
    startTimerHz (kUpdatesPerSecond);
}

MigueloProcessor::~MigueloProcessor()
{
   #if JUCE_LINUX || JUCE_BSD
    // Without a window, JUCE's VST3 wrapper runs the timers on a thread of its own. It holds that one while it deletes the
    // component, but not for the controller. So with a host that drops the controller last, a timer could still be at work here.
    if (wrapperType == wrapperType_VST3) messageThreadStands.emplace();
   #endif
    stopTimer();
    for (auto* p : params) p->removeListener (this);
}

/** Whatever moves a control for the user does it with a gesture, on the message thread: window, MIDI controllers, setValue(). */
void MigueloProcessor::parameterGestureChanged (int index, bool starts)
{
    struct Moves final : juce::UndoableAction
    {
        struct Move { juce::RangedAudioParameter* param; float from, to; };
        std::vector<Move> moves; // one per parameter, however long several controllers move together

        explicit Moves (std::vector<Move> m) : moves (std::move (m)) {}
        static void set (juce::RangedAudioParameter& p, float v) { if (! juce::exactlyEqual (p.getValue(), v)) p.setValueNotifyingHost (v); }
        bool perform() override { for (const auto& m : moves) set (*m.param, m.to); return true; }
        bool undo() override    { for (const auto& m : moves) set (*m.param, m.from); return true; }
        juce::UndoableAction* createCoalescedAction (juce::UndoableAction* next) override
        {
            const auto* later = dynamic_cast<Moves*> (next);
            if (later == nullptr) return nullptr;
            auto all = std::make_unique<Moves> (moves);
            for (const auto& m : later->moves)
            {
                const auto it = std::find_if (all->moves.begin(), all->moves.end(), [&m] (const Move& o) { return o.param == m.param; });
                if (it != all->moves.end()) it->to = m.to;
                else                        all->moves.push_back (m);
            }
            return all.release();
        }
    };
    auto& param = *params[(size_t) index];
    if (starts) beforeGesture[(size_t) index] = param.getValue();
    else if (const float before = beforeGesture[(size_t) index]; ! juce::exactlyEqual (before, param.getValue()))
        undoManager.perform (new Moves ({ Moves::Move { &param, before, param.getValue() } }));
}

/** Comes on the thread that moves the parameter. What neither a preset nor a controller moves is automation. */
void MigueloProcessor::parameterValueChanged (int index, float position)
{
    const bool isPuttingBack = programIsLoading.load() && juce::MessageManager::existsAndIsCurrentThread(); // see loadPendingProgram()
    if (presets.isApplying() || midiMap.isFlushing() || isPuttingBack) hostEcho.add (index, position);
    else                                                               setAutomated (index, position, pendingProgram.load() < kNotYet);
}

bool MigueloProcessor::addAutomation (int param, int time, float position, bool isStep) noexcept
{
    if (! juce::isPositiveAndBelow (param, kNumParams)) return true; // one of the wrapper's own
    if (isNonRealtime() && ! isStep && hostEcho.contains (param, time, position)) return false; // what has happened since then counts
    hostAutomation.add (param, time, position, isStep);
    // The wrapper says nothing if the parameter is there already, and a program may be loaded before the block starts
    if (isNonRealtime()) setAutomated (param, position, time >= soundBeforeEnds);
    return true;
}

void MigueloProcessor::setAutomated (int param, float position, bool isSoundBeforeOver) noexcept
{
    fromHost[(size_t) param].store (position);
    auto& latest = automated[(size_t) param];
    const bool isIgnored = latest.load() <= kIsIgnored;
    // A program that does not sound yet will be put over this, and after that what the controllers have moved since the program change
    const bool isForNow = isIgnored && pendingProgram.load() < kNotYet && isProgramToCome();
    const bool isLost = isForNow && ! presets.getLocks().isLocked (param);
    // An export is far ahead of the timer, which passes on what they have moved. This is later, unless it is still for the sound before
    if (isNonRealtime() && ! isLost && (isSoundBeforeOver || ! isIgnored)) midiMap.forgetPendingMoves (param, params);
    if (! isIgnored)   latest.store (juce::jlimit (0.0f, 1.0f, position));
    else if (isForNow) latest.store (kIsForNow);
}

void MigueloProcessor::setValue (int index, float realValue)
{
    auto& param = getParam (index);
    param.beginChangeGesture();
    param.setValueNotifyingHost (param.convertTo0to1 (realValue));
    param.endChangeGesture();
}

void MigueloProcessor::setExportUltra (bool shouldBe)
{
    if (exportUltra.exchange (shouldBe) != shouldBe) tellHostOfNewState();
}

/** Something has changed that belongs to the song but is not a parameter: the host should save it, too. */
void MigueloProcessor::tellHostOfNewState()
{
    // In an Audio Unit the message for this would also replace the name that the user gave the sound in the host
    updateHostDisplay (wrapperType == wrapperType_AudioUnit ? ChangeDetails().withParameterInfoChanged (true)
                                                            : ChangeDetails().withNonParameterStateChanged (true));
}

void MigueloProcessor::setPitchBendFromGui (float bipolar)
{
    guiPitchBend.store (juce::jlimit (-1.0f, 1.0f, bipolar));
    guiPitchBendDirty.store (true);
}

void MigueloProcessor::setModWheelFromGui (float value01)
{
    guiModWheel.store (juce::jlimit (0.0f, 1.0f, value01));
    guiModWheelDirty.store (true);
}

//==============================================================================
void MigueloProcessor::prepareToPlay (double sampleRate, int maximumBlockSize)
{
    engine.forceUltra (isNonRealtime() && isExportUltra());
    engine.prepare (sampleRate, juce::jmax (1, maximumBlockSize));
    hostAutomation.prepare (juce::roundToInt (Engine::kGlideSeconds * sampleRate));
    samplesPerUpdate = juce::jmax (1, juce::roundToInt (sampleRate / kUpdatesPerSecond));
    hostEcho.clear();
    endSoundBefore();
    isFirstBlock = true;
    readParameters();
    engine.setParams (snapshot.data()); // hosts ask for the tail before the first block
}

void MigueloProcessor::releaseResources() { endSoundBefore(); }

void MigueloProcessor::reset()
{
    resetPending = true; // some hosts call this from another thread while the audio runs: the next block does it
}

bool MigueloProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet().isDisabled()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

double MigueloProcessor::getTailLengthSeconds() const
{
    return engine.tailSeconds();
}

//==============================================================================
// Programs are the presets in the bank of the current one, up to 128. But the LV2 bundle lists them in a file that is written
// when the plugin is built, and hosts of Audio Units keep the names they read at first: there they are always the factory's, all of them.
// MIDI program changes choose from the current bank in any case.
bool MigueloProcessor::hasFixedPrograms() const
{
    return wrapperType == wrapperType_LV2 || wrapperType == wrapperType_AudioUnit || wrapperType == wrapperType_AudioUnitv3;
}

int MigueloProcessor::getNumPrograms()
{
    // VST3 hosts read this number only once
    if (wrapperType == wrapperType_VST3) return PresetManager::kNumPrograms;
    return juce::jmax (1, hasFixedPrograms() ? (int) PresetLibrary::getFactoryPresets().size() : presets.getNumPrograms());
}

int MigueloProcessor::getCurrentProgram()
{
    if (wrapperType != wrapperType_AudioUnit) return presets.getCurrentProgram();
    // What is not in its list, like the user's own sounds, has the number after it, which goes with their name. Apple's base class
    // ignores those below zero.
    const auto p = presets.getCurrent();
    const auto& factory = PresetLibrary::getFactoryPresets();
    const int place = p.number - 1;
    return p.isFactory && juce::isPositiveAndBelow (place, (int) factory.size()) && factory[(size_t) place].name == p.name ? place : getNumPrograms();
}

const juce::String MigueloProcessor::getProgramName (int program)
{
    const auto& factory = PresetLibrary::getFactoryPresets();
    const auto name = ! hasFixedPrograms() ? presets.getProgramName (program)
                    : juce::isPositiveAndBelow (program, (int) factory.size()) ? factory[(size_t) program].name : presets.getCurrent().name;
    return name.isNotEmpty() ? name : juce::String ("-"); // VST3 has 128 of them, and none may be nameless
}

void MigueloProcessor::setCurrentProgram (int program)
{
    midiMap.forgetPendingMoves (presets.getLocks()); // what was moved before belongs to the sound before
    for (auto& position : automated) position.store (kIsIgnored);
    wheelSinceProgram.store (-1.0f);
    pendingProgram.store (hasFixedPrograms() ? program + kFactoryProgram : program);
    if (! juce::MessageManager::existsAndIsCurrentThread()) // update() will do it
    {
        // Where macOS runs an Audio Unit in a process of its own, this is always so, and the host may save the sound at once.
        // The first signal can still be for an older program. If the message thread is waiting for this one, the sound comes later
        if (wrapperType == wrapperType_AudioUnit)
            for (int i = 0; i < 20 && isProgramToCome(); ++i) programLoaded.wait (10);
        return;
    }
    loadPendingProgram();
    reportedLoads.store (presets.getLoadCount()); // the host knows
}

/** Message thread. False if there was none. */
bool MigueloProcessor::loadPendingProgram()
{
    if (const int waiting = pendingProgram.load(); waiting < 0 || (waiting >= kNotYet && isNonRealtime())) return false;
    programIsLoading.store (true); // first this: an export looks at both, and one of them must say that the sound is still to come
    const int program = pendingProgram.exchange (-1) % kNotYet; // before it is loaded, so that the next one is not lost if it arrives meanwhile
    if (program >= kFactoryProgram) presets.loadFactoryPreset (program - kFactoryProgram);
    else                            presets.loadProgram (program);
    if (const float wheel = wheelSinceProgram.load(); wheel >= 0.0f) setModWheelFromGui (wheel); // it came after the program change
    for (size_t i = 0; i < params.size(); ++i) // and so did this, which an export has played already. The host may have moved it meanwhile
    {
        auto& param = *params[i];
        float latest, done = -1.0f;
        while ((latest = automated[i].load()) >= 0.0f && ! juce::exactlyEqual (latest, done))
        {
            if (! juce::exactlyEqual (param.convertFrom0to1 (latest), param.convertFrom0to1 (param.getValue()))) param.setValueNotifyingHost (latest);
            done = latest;
        }
    }
    programIsLoading.store (false);
    return true;
}

void MigueloProcessor::putNextSound() noexcept
{
    // Automation goes on, and in the end the sound is loaded. What the parameters say does not count: the program before
    // this one may still be moving them
    for (size_t i = 0; i < values.size(); ++i)
        if (paramInfo ((int) i).inPreset)
        {
            float position = automated[i].load();
            if (position <= kIsForNow) position = fromHost[i].load();
            if (position >= 0.0f) nextSound[i] = params[i]->convertFrom0to1 (position);
            snapshot[i] = nextSound[i];
        }
}

/** After a program change in an export: from now on all of the host's automation is for the new sound, which can be loaded. */
void MigueloProcessor::endSoundBefore() noexcept
{
    if (int program = pendingProgram.load(); program >= kNotYet)
    {
        for (auto& position : automated)
            if (position.load() <= kIsIgnored) position.store (kNotAutomated);
        pendingProgram.compare_exchange_strong (program, program - kNotYet);
    }
    soundBeforeEnds = 0;
}

/** Takes over what the parameters say now. Only those that have moved are converted. */
void MigueloProcessor::readParameters() noexcept
{
    for (size_t i = 0; i < params.size(); ++i)
        if (const float position = params[i]->getValue(); ! juce::exactlyEqual (position, positions[i]))
        {
            positions[i] = position;
            values[i] = params[i]->convertFrom0to1 (position);
        }
    snapshot = values;
}

/** Plays on, and starts the moves of the host's automation on the way: all that are due by then, those of the last sample, too. */
void MigueloProcessor::playUntil (int end, float* left, float* right) noexcept
{
    const auto& moves = hostAutomation.getMoves();
    for (;;)
    {
        for (; nextMove < moves.size(); ++nextMove)
        {
            const auto& m = moves[nextMove];
            if (m.isCrossedOut) continue;
            const auto k = (size_t) m.param;
            const float value = params[k]->convertFrom0to1 (m.position); // what the parameter says, to the last bit: see the end of processBlock()
            const bool isNew = ! juce::exactlyEqual (value, snapshot[k]);
            if (isNew && m.start > playedTo) break; // a curve that stays where it is does not cut the block
            if (isNew) movedAt[k] = blockFrom + m.time;
            if (playsLatestProgram())
            {
                if (automated[k].load() <= kIsIgnored && m.time < soundBeforeEnds) continue;
                automated[k].store (hostAutomation.getLatest (m.param)); // a program change in this block has forgotten it
            }
            if (! isNew) continue;
            snapshot[k] = value;
            engine.moveParam (snapshot.data(), m.param, m.end - m.start);
        }
        if (playedTo >= end) return;

        // Some hosts send a jump for every sample, and pieces that are shorter than a control block would cost too much. Lines start on a
        // grid of such blocks. They do not count: at a new bar one parameter jumps where the line of another one starts, together with a note
        const int start = nextMove == moves.size() ? end : moves[nextMove].start;
        const bool isOnGrid = start % kControlBlock == 0;
        const int next = juce::jmin (end, isOnGrid ? start : juce::jmax (start, lastCut + kControlBlock));
        if (next < end && ! isOnGrid) lastCut = next;
        if (left != nullptr) engine.process (left + playedTo, right + playedTo, next - playedTo);
        playedTo = next;
    }
}

/** A controller has the last word in its block, but a curve of the host goes on under it. */
void MigueloProcessor::countHiddenMoves() noexcept
{
    for (const auto& move : hostAutomation.getMoves())
        if (move.isCrossedOut && move.isHidden && move.start <= playedTo)
            movedAt[(size_t) move.param] = juce::jmax (movedAt[(size_t) move.param], blockFrom + move.time);
}

void MigueloProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())                engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())          engine.noteOff (m.getNoteNumber());
    else if (m.isPitchWheel())       engine.pitchBend (juce::jlimit (-1.0f, 1.0f, (float) (m.getPitchWheelValue() - 8192) / 8191.0f));
    else if (m.isChannelPressure())  engine.aftertouch ((float) m.getChannelPressureValue() / 127.0f);
    else if (m.isAftertouch())       engine.aftertouch ((float) m.getAfterTouchValue() / 127.0f);
    else if (m.isProgramChange())
    {
        const int program = m.getProgramChangeNumber();
        const bool isExport = isNonRealtime(); // which is faster than the timer
        std::optional<float> wheel;
        const auto isThere = isExport ? presets.getProgramValues (program, nextSound, wheel) : std::nullopt;
        const bool playsAtOnce = isThere.value_or (false);
        if (isExport && ! playsAtOnce && (isThere.has_value() || playsNextSound)) return; // no such program: the one before is still to be loaded

        // What the controllers do from now on is for the new sound, and in an export so is what the host moves, unless that is the end of a
        // curve. While playing, the program is loaded in some milliseconds, and nothing that comes before then stays
        const auto& locks = presets.getLocks();
        midiMap.forgetPendingMoves (locks);
        countHiddenMoves();
        soundBeforeEnds = 0;
        for (int i = 0; i < kNumParams; ++i)
        {
            const auto moved = movedAt[(size_t) i];
            const bool isMoving = moved == blockFrom || blockFrom + playedTo - moved <= samplesPerUpdate;
            const bool isEnding = isMoving && paramInfo (i).type == ParamType::Float && ! locks.isLocked (i);
            automated[(size_t) i].store (playsAtOnce && ! isEnding ? kNotAutomated : kIsIgnored);
            if (playsAtOnce && isEnding) soundBeforeEnds = playedTo + samplesPerUpdate;
        }
        isProgramNew = true;
        if (playsAtOnce)
        {
            locks.keep (snapshot.data(), nextSound.data());
            putNextSound();
            engine.setParams (snapshot.data());
            for (auto& move : hostAutomation.getMoves()) // the sound before had these, and its controllers do not count for the others
                move.isCrossedOut = move.time <= playedTo || (move.isCrossedOut && locks.isLocked (move.param));
            nextMove = 0;
            const bool wasMoved = playsNextSound ? nextSoundMovesWheel : presets.hasMovedWheel(); // see PresetManager::placeWheel()
            if (wheel.has_value() || wasMoved) engine.modWheel (wheel.value_or (0.0f));
            nextSoundMovesWheel = wheel.has_value();
            playsNextSound = true;
        }
        wheelSinceProgram.store (-1.0f);
        pendingProgram.store (playsAtOnce ? program + kNotYet : program); // what is automated in the rest of the block has to stay, too
    }
    else if (m.isAllNotesOff())      engine.allNotesOff();
    else if (m.isAllSoundOff())      engine.allSoundOff();
    else if (m.isResetAllControllers())
    {
        // Hosts send this when they stop. The wheel stays: its position can be part of the preset.
        engine.pitchBend (0.0f);
        engine.aftertouch (0.0f);
        engine.expression (1.0f);
        engine.sustainPedal (false);
    }
    else if (m.isController())
    {
        const int cc = m.getControllerNumber();
        const float value = (float) m.getControllerValue() / 127.0f;

        // Fixed performance controllers. Everything else goes through the user's CC map.
        if (cc == 1)
        {
            engine.modWheel (value);
            wheelSinceProgram.store (value);
            guiModWheelDirty.store (false); // where a program has put it is older, also if that is being loaded right now
        }
        else if (cc == 11)  engine.expression (value);
        else if (cc == 64)  engine.sustainPedal (m.getControllerValue() >= 64);

        const auto before = snapshot;
        const bool isSoundThere = isNonRealtime() && (playsLatestProgram() || ! (isLoading || isProgramToCome()));
        if (const int param = midiMap.handleController (cc, m.getControllerValue(), snapshot.data(), isSoundThere); param >= 0)
        {
            float latest = before[(size_t) param];
            for (auto& move : hostAutomation.getMoves()) // until the parameter follows, the controller has the last word
                if (move.param == param && ! std::exchange (move.isCrossedOut, true))
                {
                    const float next = params[(size_t) param]->convertFrom0to1 (move.position);
                    move.isHidden = ! juce::exactlyEqual (std::exchange (latest, next), next);
                }
            engine.setParams (snapshot.data());
        }
    }
}

void MigueloProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto startTicks = juce::Time::getHighResolutionTicks();
    const int numSamples = buffer.getNumSamples();

    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    if (resetPending.exchange (false))
    {
        engine.reset();
        hostAutomation.forgetPast();
        isFirstBlock = true;
    }
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true); // merges the on-screen keyboard

    hostAutomation.makeMoves (numSamples);
    const auto moves = midiMap.getPendingMoves(); // first these, then the parameters
    isLoading = isProgramToCome();
    if (! isLoading) playsNextSound = false; // the parameters have followed
    const auto before = snapshot;
    readParameters();
    if (playsNextSound) putNextSound();
    // The parameters are at the end of the block already. It starts where they were, but the first one of all where the first line leads:
    // nobody has heard anything yet
    const bool isFirst = isFirstBlock;
    isFirstBlock = isFirst && numSamples == 0;
    auto previous = seenFromHost;
    for (auto m = hostAutomation.getMoves().crbegin(); m != hostAutomation.getMoves().crend(); ++m)
    {
        const auto k = (size_t) m->param;
        snapshot[k] = isFirst && m->start == 0 ? params[k]->convertFrom0to1 (m->position) : before[k];
        seenFromHost[k] = fromHost[k].load(); // this one moves in playUntil()
    }
    auto held = midiMap.apply (moves, snapshot.data());
    if (isNonRealtime() && playsLatestProgram()) held.reset(); // what the host sends for these is still for the sound before: see setAutomated()
    // The parameters without times: the host has moved them, and that can be heard, or only a controller hides it
    for (size_t i = 0; i < movedAt.size(); ++i)
        if (const float position = fromHost[i].load(); ! juce::exactlyEqual (std::exchange (seenFromHost[i], position), position)
                                                       && (held[i] || ! juce::exactlyEqual (snapshot[i], before[i]))) movedAt[i] = blockFrom;
    if (isFirst) // nothing is moving yet
    {
        movedAt.fill (std::numeric_limits<int>::min());
        if (! isLoading)
            for (auto& position : automated) position.store (kNotAutomated);
    }
    for (auto& m : hostAutomation.getMoves())
    {
        m.isCrossedOut = held[(size_t) m.param];
        m.isHidden = ! juce::exactlyEqual (std::exchange (previous[(size_t) m.param], m.position), m.position) && m.isCrossedOut;
    }
    engine.forceUltra (isNonRealtime() && isExportUltra()); // some hosts say so without starting anew
    engine.setParams (snapshot.data(), numSamples);

    Transport t;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            // Without a position there is nothing to lock to, so the synth keeps its own time
            t.bpm = pos->getBpm().orFallback (120.0);
            t.playing = pos->getIsPlaying() && pos->getPpqPosition().hasValue();
            t.ppq = pos->getPpqPosition().orFallback (0.0);
        }
    engine.setTransport (t);

    if (guiPitchBendDirty.exchange (false)) engine.pitchBend (guiPitchBend.load());
    if (! playsNextSound && guiModWheelDirty.exchange (false)) engine.modWheel (guiModWheel.load()); // until then it may be for an older sound

    float* left = buffer.getNumChannels() > 0 ? buffer.getWritePointer (0) : nullptr;
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    nextMove = 0;
    playedTo = 0;
    lastCut = -kControlBlock;
    for (const auto metadata : midi)
    {
        playUntil (juce::jmin (metadata.samplePosition, numSamples), left, right); // automation at the same sample comes first
        handleMidi (metadata.getMessage());
    }
    playUntil (numSamples, left, right);
    if (playsNextSound) nextSound = snapshot; // where it goes on if the host chooses a program from its list
    countHiddenMoves();
    blockFrom += numSamples;
    // Hosts with one value per block send the next one with the next block, however long this one was
    if (soundBeforeEnds > 0) soundBeforeEnds = juce::jmax (soundBeforeEnds - numSamples, isProgramNew ? 1 : 0);
    if (soundBeforeEnds == 0) endSoundBefore();
    isProgramNew = false;
    if (isNonRealtime()) hostEcho.blockIsOver();
    else                 hostEcho.clear();

    midi.clear();

   #if JUCE_LINUX || JUCE_BSD
    // Some VST3 hosts have a run loop only for the window. Once that is closed, JUCE's timers stand still:
    // then what the controllers have moved reaches the parameters from here
    if (wrapperType == wrapperType_VST3 && (int) (juce::Time::getMillisecondCounter() - lastUpdate.load()) > 500)
    {
        for (size_t i = 0; i < params.size(); ++i)
            if (! juce::exactlyEqual (snapshot[i], values[i]))
            {
                params[i]->setValueNotifyingHost (params[i]->convertTo0to1 (snapshot[i]));
                seenFromHost[i] = fromHost[i].load(); // this was not the host
            }
        midiMap.forgetPendingMoves();
    }
   #endif

    if (numSamples > 0 && getSampleRate() > 0.0)
    {
        const double used = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - startTicks);
        const float load = (float) (used * getSampleRate() / numSamples);
        auto& smoothed = engine.telemetry().cpuLoad;
        smoothed.store (smoothed.load (std::memory_order_relaxed) * 0.95f + load * 0.05f, std::memory_order_relaxed);
    }
}

//==============================================================================
void MigueloProcessor::update()
{
    lastUpdate.store (juce::Time::getMillisecondCounter());
    if (forgetHistory.exchange (false)) undoManager.clearUndoHistory();
    const bool wasPending = loadPendingProgram();
    // A controller sends many small moves: they are one step to undo until it rests for a second
    const auto moves = midiMap.getPendingMoves();
    if (std::any_of (moves.begin(), moves.end(), [] (int value) { return value >= 0; }))
        if (const auto now = juce::Time::getMillisecondCounter(); now - std::exchange (lastMidiMove, now) > 1000) undoManager.beginNewTransaction();
    if (pendingProgram.load() < 0) midiMap.flushToParameters (moves, params); // those after a program change wait until it is loaded
    presets.update();

    if (const int names = presets.getNamesVersion(); std::exchange (reportedNames, names) != names)
        vst3Programs.setNames (presets.getProgramNames());
    if (const int loads = presets.getLoadCount(); reportedLoads.exchange (loads) != loads)
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    if (wasPending) programLoaded.signal();
}

//==============================================================================
// A song may go through version 1.0 and come back. That one takes a destination it does not have for its last one, the reverb. And what it
// does not know in the values it writes again as it was, even next to another sound. So these values say whose they are, and how they
// were when that sound was loaded.
// This version may find a destination of a later one in its turn: here it is none, and it stays in the song as long as the sound does.
namespace
{
int indexOf (const juce::ValueTree& param) { return findParam (param["id"].toString().toStdString()); }

bool isNew (int param, float value) { return param >= kNumFirstParams || (paramInfo (param).firstChoices > 0 && value >= (float) paramInfo (param).firstChoices); }

bool isOfLaterVersion (const juce::ValueTree& param)
{
    const int i = indexOf (param);
    return i < 0 || ((int) param["value"] == 0 && ! ((float) param["newValue"] <= paramInfo (i).max));
}

PresetInfo currentOf (const juce::ValueTree& values)
{
    PresetInfo current;
    for (const auto& param : values)
        if (const int i = indexOf (param); i >= 0) current.values[(size_t) i] = param["value"];
    return current;
}

/** The sound as it was loaded, which the preset only tells if somebody has changed the values since. */
PresetInfo originalOf (const juce::ValueTree& values, const juce::ValueTree& preset)
{
    PresetInfo original;
    return PresetLibrary::fromJson (juce::JSON::parse (preset["original"].toString()), original) ? original : currentOf (values);
}

/** Names do not say enough: all random sounds have the same one, and people's own presets often that of the factory's they come from.
    So the lists and switches count, too, which are the same numbers in every version. */
juce::String nameOf (const juce::ValueTree& preset, bool isFactory, const PresetInfo& sound)
{
    juce::String choices;
    for (int i = 0; i < kNumFirstParams; ++i)
        if (const float value = sound.values[(size_t) i]; paramInfo (i).inPreset && paramInfo (i).type != ParamType::Float)
            choices << (isNew (i, value) ? 0 : juce::roundToInt (value)) << ' ';
    return (isFactory ? "factory/" : "own/") + preset["bank"].toString() + "/" + preset["slot"].toString() + "/" + preset["name"].toString()
         + "/" + juce::String::toHexString (choices.hashCode64());
}

juce::ValueTree forAnyVersion (juce::ValueTree values, const juce::ValueTree& preset)
{
    const auto original = originalOf (values, preset);
    const auto name = nameOf (preset, preset["factory"], original);
    const bool areOfAnother = values["newValuesOf"].toString() != name;
    values.setProperty ("newValuesOf", name, nullptr);
    values.setProperty ("newValuesSaved", nameOf (preset, false, currentOf (values)), nullptr); // so it is called when somebody saves it there
    for (int c = values.getNumChildren(); --c >= 0;)
    {
        auto param = values.getChild (c);
        const int i = indexOf (param);
        if (isOfLaterVersion (param) && ! areOfAnother) continue;
        param.removeProperty ("newValue", nullptr);
        param.removeProperty ("loaded", nullptr);
        if (i < 0)
        {
            values.removeChild (c, nullptr);
            continue;
        }
        if (isNew (i, original.values[(size_t) i])) param.setProperty ("loaded", original.values[(size_t) i], nullptr);
        if (i < kNumFirstParams && isNew (i, param["value"]))
        {
            param.setProperty ("newValue", param["value"], nullptr);
            param.setProperty ("value", 0.0f, nullptr);
        }
    }
    return values;
}

/** Puts what is new back into the values and, for Revert, into the preset. */
juce::ValueTree fromAnyVersion (juce::ValueTree values, juce::ValueTree preset, int version)
{
    auto original = originalOf (values, preset);
    const auto name = nameOf (preset, preset["factory"], original);
    const auto isName = [&] (const char* property) { return values[property].toString() == name; };
    const bool wasInVersion1 = version < 2, areOfAnother = wasInVersion1 && ! isName ("newValuesOf") && ! isName ("newValuesSaved");
    for (int c = values.getNumChildren(); --c >= 0;)
    {
        auto param = values.getChild (c);
        const int i = indexOf (param);
        if (areOfAnother)
        {
            if (i >= kNumFirstParams) values.removeChild (c, nullptr);
            continue;
        }
        if (param.hasProperty ("newValue") && (int) param["value"] == 0 && ! isOfLaterVersion (param)) param.setProperty ("value", param["newValue"], nullptr);
        if (i >= 0 && param.hasProperty ("loaded") && (i >= kNumFirstParams || original.values[(size_t) i] < 0.5f)) original.values[(size_t) i] = param["loaded"];
    }
    if (wasInVersion1 && ! areOfAnother && original.values != currentOf (values).values) // somebody has changed it
        preset.setProperty ("original", PresetLibrary::toText (PresetLibrary::toJson (original), true), nullptr);
    return values;
}
} // namespace

void MigueloProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root ("MigueloState");
    root.setProperty ("version", 2, nullptr);
    root.setProperty ("scale", editorScale.load(), nullptr);
    if (editorScaleRefused.load()) root.setProperty ("scaleRefused", true, nullptr);
    root.setProperty ("modWheel", getModWheel(), nullptr);
    root.setProperty ("exportUltra", isExportUltra(), nullptr);
    const auto preset = presets.toState();
    root.appendChild (forAnyVersion (apvts.copyState(), preset), nullptr);
    root.appendChild (preset, nullptr);

    if (const auto xml = root.createXml())
        copyXmlToBinary (*xml, dest);
}

void MigueloProcessor::setStateInformation (const void* data, int size)
{
    // JUCE trusts that the text behind its header is correct UTF-8, but damaged sessions may hold anything
    constexpr int header = 8;
    if (size <= header || ! juce::CharPointer_UTF8::isValidString (static_cast<const char*> (data) + header, size - header)) return;

    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;

    const auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType ("MigueloState")) return;

    editorScale.store (juce::jlimit (0.0f, 3.0f, (float) root.getProperty ("scale", 0.0f)));
    editorScaleRefused.store (root.getProperty ("scaleRefused", false));
    setModWheelFromGui (root.getProperty ("modWheel", 0.0f));
    exportUltra.store (root.getProperty ("exportUltra", false));

    midiMap.forgetPendingMoves();
    pendingProgram.store (-1);
    const auto preset = root.getChildWithName ("Preset");
    if (const auto state = root.getChildWithName (apvts.state.getType()); state.isValid())
        apvts.replaceState (fromAnyVersion (state.createCopy(), preset, root.getProperty ("version", 1)));
    presets.fromState (preset);
    if (wrapperType == wrapperType_AudioUnit) reportedLoads.store (presets.getLoadCount()); // the host knows the name, perhaps one that the user gave the sound there
    if (juce::MessageManager::existsAndIsCurrentThread()) undoManager.clearUndoHistory();
    else                                                  forgetHistory.store (true); // it belongs to the message thread: update() will do it
}

juce::AudioProcessorEditor* MigueloProcessor::createEditor()
{
    return new MigueloEditor (*this);
}

} // namespace miguelo

//==============================================================================
#if HAS_CLAP_JUCE_EXTENSIONS
/** The CLAP wrapper takes the automation of a block before it plays it, too, but it offers it with its times to a class like this one. */
struct ClapProcessor final : miguelo::MigueloProcessor, clap_juce_extensions::clap_juce_audio_processor_capabilities
{
    using MigueloProcessor::MigueloProcessor;

    bool supportsDirectEvent (uint16_t space, uint16_t type) override { return space == CLAP_CORE_EVENT_SPACE_ID && type == CLAP_EVENT_PARAM_VALUE; }
    void handleDirectEvent (const clap_event_header_t* event, int blockStart) override
    {
        const auto* change = reinterpret_cast<const clap_event_param_value*> (event);
        if (const auto* p = findParameterByParameterId (change->param_id))
            addAutomation (p->processorParam->getParameterIndex(), (int) event->time - blockStart, (float) change->value, true);
        handleParameterChange (change); // what the wrapper does without this class
    }
};
#else
using ClapProcessor = miguelo::MigueloProcessor;
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ClapProcessor (miguelo::PresetLibrary::getStartPreset());
}
