// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "MidiMap.h"

#include "PresetLibrary.h"
#include "TextFile.h"

namespace miguelo
{
namespace
{
int representative (int param)
{
    for (const auto& t : kSyncedTimes)
        if (param == t.synced) return t.free;
    return param;
}

std::array<int, 128> factoryAssignment()
{
    std::array<int, 128> found;
    found.fill (-1);
    for (int i = 0; i < kNumParams; ++i)
        if (const int cc = paramInfo (i).defaultCC; cc >= 0) found[(size_t) cc] = representative (i);
    return found;
}

constexpr int kParamUnit = 1 << 7, kNumberUnit = 1 << 16; // of a move: see MidiMap::getPendingMoves()
static_assert ((kNumParams + 1) * kParamUnit <= kNumberUnit);

/** The parameter that a move is for in any case, -1 = that depends on the Sync switch. */
int certainParam (int move) { return move % kNumberUnit / kParamUnit - 1; }

struct Target { int param = -1; float position = 0.0f; };

/** What a move of a controller means while the Sync switches are as they are. */
template <typename IsOn>
Target findTarget (const MidiAssignment& assignment, int cc, int move, const IsOn& isOn)
{
    const int certain = certainParam (move);
    Target target { certain >= 0 ? representative (certain) : assignment.getParam (cc), (float) (move % kParamUnit) / 127.0f };
    if (target.param < 0) return target;

    const auto& info = paramInfo (target.param);
    if (cc == info.defaultCC) target.position = info.controllerStart + (1.0f - info.controllerStart) * target.position;
    for (const auto& t : kSyncedTimes)
        if (target.param == t.free)
        {
            if (certain >= 0 ? certain == t.synced : isOn (t.sync)) target.param = t.synced;
            // Controllers go from slow to fast, as in the list of note lengths, though this time in milliseconds grows
            else if (t.free == arpParam (ArpTimeMs)) target.position = 1.0f - target.position;
            break;
        }
    return target;
}

juce::File assignmentFile()
{
    return PresetLibrary::getUserFolder().getSiblingFile ("midi-map.json");
}
} // namespace

//==============================================================================
MidiAssignment::MidiAssignment()
{
    use (factoryAssignment());
    load();
}

int MidiAssignment::getCc (int param) const
{
    for (int cc = 0; cc < 128; ++cc)
        if (getParam (cc) == representative (param)) return cc;
    return -1;
}

void MidiAssignment::remove (int param)
{
    for (auto& p : params)
        if (p.load() == representative (param)) p.store (-1);
}

void MidiAssignment::assign (int param, int cc)
{
    if (cc < 0 || cc > 127 || param < 0 || param >= kNumParams) return;
    load();
    remove (param);
    params[(size_t) cc].store (representative (param));
    save();
}

void MidiAssignment::clear (int param)
{
    load();
    remove (param);
    save();
}

void MidiAssignment::reset()
{
    isKnown = true; // or does not matter any more
    isUnsaved = ! assignmentFile().deleteFile(); // no file = factory assignment
    root = juce::var();
    use (factoryAssignment());
}

void MidiAssignment::load()
{
    if (isUnsaved) return; // the file is older than what counts here
    juce::var json;
    if (readJsonFile (assignmentFile(), json).failed()) return; // what counts here goes on
    isKnown = true;
    root = json;
    auto found = factoryAssignment();
    if (const auto* map = json.getProperty ("cc", {}).getDynamicObject())
    {
        found.fill (-1);
        for (const auto& entry : map->getProperties())
        {
            const int cc = entry.name.toString().getIntValue();
            const int param = findParam (entry.value.toString().toStdString());
            if (cc >= 0 && cc < 128 && param >= 0) found[(size_t) cc] = representative (param);
        }
    }
    use (found);
}

void MidiAssignment::use (const std::array<int, 128>& found)
{
    for (size_t cc = 0; cc < found.size(); ++cc) params[cc].store (found[cc]);
}

void MidiAssignment::save()
{
    if (! isKnown) return; // the user's assignments are in there, out of reach. This one counts until they can be read
    auto map = std::make_unique<juce::DynamicObject>();
    if (const auto* before = root.getProperty ("cc", {}).getDynamicObject()) // what this version does not know stays, unless its controller is taken
        for (const auto& entry : before->getProperties())
            if (findParam (entry.value.toString().toStdString()) < 0) map->setProperty (entry.name, entry.value);
    for (int cc = 0; cc < 128; ++cc)
        if (const int param = getParam (cc); param >= 0)
            map->setProperty (juce::String (cc), juce::String (paramInfo (param).id));

    if (root.getDynamicObject() == nullptr) root = new juce::DynamicObject();
    root.getDynamicObject()->setProperty ("format", "miguelo-midi-map");
    root.getDynamicObject()->setProperty ("cc", juce::var (map.release()));
    isUnsaved = writeTextFile (assignmentFile(), juce::JSON::toString (root)).failed(); // then it counts until the host is closed
}

//==============================================================================
MidiMap::MidiMap()
{
    forgetPendingMoves();
    assignment->load(); // another process may have changed it since the first instance
}

int MidiMap::handleController (int cc, int value, float* values, bool isSoundThere) noexcept
{
    if (cc < 0 || cc > 127 || value < 0 || value > 127) return -1;
    if (learning.load (std::memory_order_acquire))
    {
        learnedCc.store (cc, std::memory_order_release);
        return -1;
    }

    const auto target = findTarget (*assignment, cc, value, [values] (int sync) { return values[sync] >= 0.5f; });
    if (target.param < 0) return -1;
    values[target.param] = hostToValue (paramInfo (target.param), target.position);
    moveNumber = (moveNumber + 1) % (0x40000000 / kNumberUnit);
    pending[(size_t) cc].store (moveNumber * kNumberUnit + (isSoundThere ? target.param + 1 : 0) * kParamUnit + value, std::memory_order_release);
    return target.param;
}

MidiMap::Moves MidiMap::getPendingMoves() const noexcept
{
    Moves moves;
    for (size_t cc = 0; cc < moves.size(); ++cc) moves[cc] = pending[cc].load (std::memory_order_acquire);
    return moves;
}

std::bitset<(size_t) kNumParams> MidiMap::apply (const Moves& moves, float* values) const noexcept
{
    std::bitset<(size_t) kNumParams> moved;
    for (int cc = 0; cc < 128; ++cc)
        if (const int move = moves[(size_t) cc]; move >= 0)
            if (const auto target = findTarget (*assignment, cc, move, [values] (int sync) { return values[sync] >= 0.5f; }); target.param >= 0)
            {
                values[target.param] = hostToValue (paramInfo (target.param), target.position);
                moved.set ((size_t) target.param);
            }
    return moved;
}

void MidiMap::forgetPendingMoves() noexcept
{
    for (auto& p : pending) p.store (-1, std::memory_order_release);
}

void MidiMap::forgetPendingMoves (const ParamLocks& locks) noexcept
{
    for (int cc = 0; cc < 128; ++cc)
        if (const int param = assignment->getParam (cc); param < 0 || ! locks.isLocked (param)) pending[(size_t) cc].store (-1, std::memory_order_release);
}

void MidiMap::forgetPendingMoves (int param) noexcept
{
    const int shown = representative (param); // looked up once: in an export this comes with every point of the automation
    for (int cc = 0; cc < 128; ++cc)
        if (const int move = pending[(size_t) cc].load (std::memory_order_acquire); move >= 0)
            if (const int certain = certainParam (move); certain >= 0 ? certain == param : assignment->getParam (cc) == shown)
                pending[(size_t) cc].store (-1, std::memory_order_release);
}

void MidiMap::startLearning()
{
    learnedCc.store (-1);
    learnParam = -1;
    learning.store (true, std::memory_order_release);
}

void MidiMap::cancelLearning()
{
    learning.store (false, std::memory_order_release);
    learnParam = -1;
}

void MidiMap::controlTouched (int paramIndex)
{
    if (isLearning() && paramInfo (paramIndex).automatable)
        learnParam = paramIndex;
}

void MidiMap::flushToParameters (const Moves& moves, const std::array<juce::RangedAudioParameter*, (size_t) kNumParams>& params)
{
    if (isLearning())
    {
        const int cc = learnedCc.load (std::memory_order_acquire);
        if (cc >= 0 && learnParam >= 0)
        {
            const int param = learnParam;
            cancelLearning();
            assign (param, cc);
        }
        return;
    }

    flushing.store (juce::Thread::getCurrentThreadId());
    for (int cc = 0; cc < 128; ++cc)
    {
        int move = moves[(size_t) cc];
        if (move < 0 || pending[(size_t) cc].load (std::memory_order_acquire) < 0) continue; // the second one: forgotten since then

        const auto target = findTarget (*assignment, cc, move, [&params] (int sync) { return params[(size_t) sync]->getValue() >= 0.5f; });
        if (target.param >= 0)
            if (auto* p = params[(size_t) target.param]; std::fabs (p->getValue() - target.position) > 1.0e-4f)
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (target.position);
                p->endChangeGesture();
            }
        pending[(size_t) cc].compare_exchange_strong (move, -1, std::memory_order_acq_rel); // unless it has moved again
    }
    flushing.store (nullptr);
}

} // namespace miguelo
