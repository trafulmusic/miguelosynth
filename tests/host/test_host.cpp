// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The VST3 and the CLAP as a Linux host sees them: through the interfaces of the formats, and without a window. What the wrappers do does
// not come up in tests/plugin, and that of JUCE only passes on the times of the automation, and keeps the places of the parameters, with
// cmake/patch-juce.cmake.
// Usage: miguelo_host_tests <Miguelo Synth.so or Miguelo Synth.clap> [substring of the test names to run]
#include "support/Analysis.h"
#include "support/MiniTest.h"

#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivstmessage.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#if __has_include (<clap/clap.h>) // not without MIGUELO_BUILD_CLAP
 #include <clap/clap.h>
#endif

#include <dlfcn.h>
#include <stdlib.h>

#include <cstring>
#include <memory>

namespace
{
constexpr int kLargestBlock = 1024;

struct Point { int time; double position; }; // in the block, and from 0 to 1
using Points = std::vector<Point>;

/** A note that sounds from the first block on, and the automation of one parameter. */
struct Plugin
{
    virtual ~Plugin() = default;
    virtual bool choose (const std::string& parameter) = 0;
    virtual void process (float** channels, int samples, const Points&, bool startsNote) = 0;
    /** Automation without a block. */
    virtual void flush (const Points&) = 0;

    void play (int samples, const Points& points = {})
    {
        std::vector<float> left ((size_t) samples), right (left);
        float* channels[] { left.data(), right.data() };
        process (channels, samples, points, sound.empty());
        sound.insert (sound.end(), left.begin(), left.end());
    }
    std::vector<float> sound;
};

void* library = nullptr;

template <typename Function>
Function* find (const char* name) { return reinterpret_cast<Function*> (dlsym (library, name)); }

//==============================================================================
namespace vst3
{
using namespace Steinberg;

/** For the objects of the host. They live as long as it wants, so nobody has to count. */
template <typename Interface>
struct Own : Interface
{
    tresult PLUGIN_API queryInterface (const TUID, void** object) override { *object = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override  { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

struct Queue final : Own<Vst::IParamValueQueue>
{
    Vst::ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override         { return (int32) points.size(); }
    tresult PLUGIN_API getPoint (int32 i, int32& time, Vst::ParamValue& value) override
    {
        time = points[(size_t) i].time;
        value = points[(size_t) i].position;
        return kResultOk;
    }
    tresult PLUGIN_API addPoint (int32, Vst::ParamValue, int32&) override { return kResultFalse; }

    Vst::ParamID id = 0;
    Points points;
};

struct Changes final : Own<Vst::IParameterChanges>
{
    int32 PLUGIN_API getParameterCount() override                                             { return queue.points.empty() ? 0 : 1; }
    Vst::IParamValueQueue* PLUGIN_API getParameterData (int32) override                       { return &queue; }
    Vst::IParamValueQueue* PLUGIN_API addParameterData (const Vst::ParamID&, int32&) override { return nullptr; }

    Queue queue;
};

struct Notes final : Own<Vst::IEventList>
{
    int32 PLUGIN_API getEventCount() override                     { return (int32) events.size(); }
    tresult PLUGIN_API getEvent (int32 i, Vst::Event& e) override { e = events[(size_t) i]; return kResultOk; }
    tresult PLUGIN_API addEvent (Vst::Event&) override            { return kResultFalse; }

    std::vector<Vst::Event> events;
};

struct Instance final : Plugin
{
    Instance()
    {
        auto* factory = find<IPluginFactory*()> ("GetPluginFactory")();
        for (int32 i = 0; i < factory->countClasses(); ++i)
            if (PClassInfo info; factory->getClassInfo (i, &info) == kResultOk && std::strcmp (info.category, kVstAudioEffectClass) == 0)
                factory->createInstance (info.cid, Vst::IComponent_iid, reinterpret_cast<void**> (&component));
        component->initialize (nullptr);
        TUID controllerClass;
        component->getControllerClassId (controllerClass);
        factory->createInstance (controllerClass, Vst::IEditController_iid, reinterpret_cast<void**> (&controller));
        controller->initialize (nullptr);
        component->queryInterface (Vst::IConnectionPoint_iid, reinterpret_cast<void**> (&componentEnd));
        controller->queryInterface (Vst::IConnectionPoint_iid, reinterpret_cast<void**> (&controllerEnd));
        componentEnd->connect (controllerEnd);
        controllerEnd->connect (componentEnd);

        component->queryInterface (Vst::IAudioProcessor_iid, reinterpret_cast<void**> (&processor));
        Vst::ProcessSetup setup { Vst::kRealtime, Vst::kSample32, kLargestBlock, 48000.0 };
        processor->setupProcessing (setup);
        component->activateBus (Vst::kAudio, Vst::kOutput, 0, true);
        component->activateBus (Vst::kEvent, Vst::kInput, 0, true);
        component->setActive (true);
        processor->setProcessing (true);
    }
    ~Instance() override
    {
        processor->setProcessing (false);
        component->setActive (false);
        componentEnd->disconnect (controllerEnd);
        controllerEnd->disconnect (componentEnd);
        controller->terminate();
        component->terminate();
        for (FUnknown* object : { static_cast<FUnknown*> (processor), static_cast<FUnknown*> (componentEnd), static_cast<FUnknown*> (controllerEnd),
                                  static_cast<FUnknown*> (controller), static_cast<FUnknown*> (component) })
            object->release();
    }

    bool choose (const std::string& parameter) override
    {
        for (int32 i = 0; i < controller->getParameterCount(); ++i)
            if (Vst::ParameterInfo info; controller->getParameterInfo (i, info) == kResultOk
                                         && std::equal (info.title, info.title + parameter.size() + 1, parameter.c_str()))
            {
                changes.queue.id = info.id;
                return true;
            }
        return false;
    }

    void process (float** channels, int samples, const Points& points, bool startsNote) override
    {
        Notes notes;
        if (startsNote)
        {
            notes.events.resize (1);
            notes.events[0].type = Vst::Event::kNoteOnEvent;
            notes.events[0].noteOn = { 0, 57, 0.0f, 1.0f, 0, -1 };
        }
        Vst::AudioBusBuffers output;
        output.numChannels = 2;
        output.channelBuffers32 = channels;
        changes.queue.points = points;
        Vst::ProcessData data;
        data.numSamples = samples;
        data.numOutputs = 1;
        data.outputs = &output;
        data.inputParameterChanges = &changes;
        data.inputEvents = &notes;
        processor->process (data);
    }
    void flush (const Points& points) override
    {
        changes.queue.points = points;
        Vst::ProcessData data; // without samples and buses
        data.inputParameterChanges = &changes;
        processor->process (data);
    }
    /** What the host's own sliders do. */
    void turn (double position) { controller->setParamNormalized (changes.queue.id, position); }
    std::string getTitle (int place) const
    {
        Vst::ParameterInfo info;
        return controller->getParameterInfo (place, info) == kResultOk ? std::string (info.title, std::find (info.title, info.title + 128, 0)) : std::string();
    }

    Vst::IComponent* component = nullptr;
    Vst::IAudioProcessor* processor = nullptr;
    Vst::IEditController* controller = nullptr;
    Vst::IConnectionPoint *componentEnd = nullptr, *controllerEnd = nullptr;
    Changes changes;
};
} // namespace vst3

//==============================================================================
#ifdef CLAP_VERSION_MAJOR
namespace clap
{
const clap_plugin_entry* entry = nullptr;

const clap_host host { CLAP_VERSION, nullptr, "Miguelo's tests", "", "", "1", [] (const clap_host*, const char*) -> const void* { return nullptr; },
                       [] (const clap_host*) {}, [] (const clap_host*) {}, [] (const clap_host*) {} };

struct Instance final : Plugin
{
    using Events = std::vector<const clap_event_header*>;

    Instance()
    {
        const auto* factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
        plugin = factory->create_plugin (factory, &host, factory->get_plugin_descriptor (factory, 0)->id);
        plugin->init (plugin);
        params = static_cast<const clap_plugin_params*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
        plugin->activate (plugin, 48000.0, 1, kLargestBlock);
        plugin->start_processing (plugin);
    }
    ~Instance() override
    {
        plugin->stop_processing (plugin);
        plugin->deactivate (plugin);
        plugin->destroy (plugin);
    }

    bool choose (const std::string& parameter) override
    {
        for (uint32_t i = 0; i < params->count (plugin); ++i)
            if (clap_param_info info; params->get_info (plugin, i, &info) && parameter == info.name)
            {
                id = info.id;
                return true;
            }
        return false;
    }

    /** With the events of a block. */
    template <typename Function>
    void with (const Points& points, bool startsNote, Function&& call)
    {
        const clap_event_note note { { sizeof (clap_event_note), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 }, -1, 0, 0, 57, 1.0 };
        std::vector<clap_event_param_value> values;
        for (const auto& p : points)
            values.push_back ({ { sizeof (clap_event_param_value), (uint32_t) p.time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 },
                                id, nullptr, -1, -1, -1, -1, p.position });
        Events events;
        if (startsNote) events.push_back (&note.header);
        for (const auto& value : values) events.push_back (&value.header);

        const clap_input_events in { &events, [] (const clap_input_events* e) { return (uint32_t) static_cast<const Events*> (e->ctx)->size(); },
                                     [] (const clap_input_events* e, uint32_t i) { return (*static_cast<const Events*> (e->ctx))[i]; } };
        const clap_output_events out { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
        call (&in, &out);
    }
    void process (float** channels, int samples, const Points& points, bool startsNote) override
    {
        with (points, startsNote, [&] (const clap_input_events* in, const clap_output_events* out)
        {
            clap_audio_buffer output {};
            output.data32 = channels;
            output.channel_count = 2;
            clap_process block {};
            block.steady_time = -1;
            block.frames_count = (uint32_t) samples;
            block.audio_outputs = &output;
            block.audio_outputs_count = 1;
            block.in_events = in;
            block.out_events = out;
            plugin->process (plugin, &block);
        });
    }
    void flush (const Points& points) override
    {
        with (points, false, [&] (const clap_input_events* in, const clap_output_events* out) { params->flush (plugin, in, out); });
    }

    const clap_plugin* plugin = nullptr;
    const clap_plugin_params* params = nullptr;
    clap_id id = 0;
};
} // namespace clap
#endif

//==============================================================================
bool isClap() { return dlsym (library, "clap_entry") != nullptr; }

std::unique_ptr<Plugin> create (const std::string& parameter)
{
    std::unique_ptr<Plugin> plugin;
   #ifdef CLAP_VERSION_MAJOR
    if (isClap()) plugin = std::make_unique<clap::Instance>();
   #endif
    if (plugin == nullptr) plugin = std::make_unique<vst3::Instance>();
    CHECK (plugin->choose (parameter));
    return plugin;
}
} // namespace

TEST_CASE ("host: a jump is heard at its sample")
{
    for (const char* parameter : { "Main Volume", "Osc A1 Volume", "Filter A Cutoff", "Osc A1 Wave" })
    {
        auto play = [&] (const Points& points)
        {
            const auto plugin = create (parameter);
            plugin->play (1024, { { 0, 0.8 } });
            for (int block = 0; block < 8; ++block) plugin->play (1024);
            plugin->play (1024, points);
            plugin->play (1024); // without points: this value is that of the parameter
            return plugin->sound;
        };
        const auto jump = isClap() ? Points { { 700, 0.3 } } : Points { { 699, 0.8 }, { 700, 0.3 } };
        const auto x = play (jump), still = play ({});
        const int first = analysis::firstDifference (x, still, 9 * 1024);
        INFO ("%s: at sample %d", parameter, first);
        CHECK (first >= 700 && first < 716); // the filters come later, and the control block is 16 samples long
        CHECK_GT (analysis::largestDifference (x, still, 11 * 1024 - 256), 0.1 * analysis::peak (still));
    }
}

TEST_CASE ("host: a curve sounds the same in blocks of any size")
{
    // Down and up in lines. A VST3 host sends the corners and where the curve is at the end of a block, a CLAP host a step now and then
    auto curve = [] (int t) { return 0.3 + 0.5 * std::abs (t % 8000 - 4000) / 4000.0; };
    auto play = [&] (int samples)
    {
        const auto plugin = create ("Osc A1 Volume");
        plugin->play (1000, { { 0, 0.8 } });
        for (int start = 0; start < 32000; start += samples)
        {
            Points points;
            for (int t = 0; t < samples; ++t)
                if (isClap() ? (start + t) % 50 == 0 : (start + t) % 4000 == 0 || t == samples - 1) points.push_back ({ t, curve (start + t) });
            plugin->play (samples, points);
        }
        return plugin->sound;
    };
    const auto expected = play (64);
    CHECK_GT (analysis::rms (expected), 0.01);
    for (const int samples : { 160, 1000 })
    {
        const double difference = analysis::largestDifference (play (samples), expected);
        INFO ("blocks of %d: %.1f dB", samples, analysis::toDb (difference / analysis::peak (expected)));
        CHECK_LT (difference, 0.002 * analysis::peak (expected));
    }
}

TEST_CASE ("host: automation without a block starts the next one")
{
    enum { WithTheNextBlock, Flush, Never };
    auto play = [] (int how)
    {
        const auto plugin = create ("Osc A1 Volume");
        plugin->play (1024, { { 0, 0.8 } });
        plugin->play (1024, { { 100, 0.8 }, { 1023, 0.7 } });
        if (how == Flush) plugin->flush ({ { 0, 0.2 } });
        plugin->play (1024, how == WithTheNextBlock ? Points { { 0, 0.2 }, { 1023, 0.4 } } : Points { { 1023, 0.4 } });
        plugin->play (1024);
        return plugin->sound;
    };
    const auto expected = play (WithTheNextBlock);
    CHECK (play (Flush) == expected);
    CHECK (play (Never) != expected);
}

TEST_CASE ("host: one value per block, at its first sample, does what a turn of the knob does")
{
    // So it was in version 1.0, and songs have to sound the same
    if (isClap())
    {
        INFO ("only for VST3: a CLAP host has no other way than events");
        return;
    }
    auto play = [] (bool isAutomation)
    {
        const auto plugin = create ("Osc A1 Volume");
        plugin->play (1024);
        for (int block = 0; block < 60; ++block)
        {
            const double position = 0.5 + 0.4 * std::sin (block * block);
            if (! isAutomation) static_cast<vst3::Instance&> (*plugin).turn (position);
            plugin->play (block % 2 == 0 ? 512 : 100, isAutomation ? Points { { 0, position } } : Points());
        }
        return plugin->sound;
    };
    const auto x = play (true);
    CHECK_GT (analysis::rms (x), 0.01);
    CHECK (x == play (false));
}

TEST_CASE ("host: what version 1.0 had stays in its place of the list")
{
    // Ardour, for one, saves automation by these places
    if (isClap())
    {
        INFO ("only for VST3: CLAP hosts go by the identifier");
        return;
    }
    const auto plugin = create ("Osc A1 Pulse Width");
    const auto& instance = static_cast<vst3::Instance&> (*plugin);
    const std::pair<int, const char*> places[] { { 0, "Osc A1 Wave" }, { 252, "Quality" }, { 253, "Bypass" }, { 254, "Program" }, { 255, "Osc A1 Pulse Width" },
                                                 { 259, "Arp Swing" }, { 260, "Amp Env Link" } };
    for (const auto& [place, title] : places)
    {
        INFO ("%d: %s", place, instance.getTitle (place).c_str());
        CHECK (instance.getTitle (place) == title);
    }
}

int main (int argc, char** argv)
{
    // Never touch the presets and settings of whoever runs this
    std::string folder = (std::filesystem::temp_directory_path() / "miguelo-tests-XXXXXX").string();
    if (mkdtemp (folder.data()) == nullptr) return 2;
    setenv ("MIGUELO_USER_DIR", folder.c_str(), 1);

    int result = 2;
    if (argc > 1) library = dlopen (std::filesystem::absolute (argv[1]).c_str(), RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr)
        std::puts (argc > 1 ? dlerror() : "usage: miguelo_host_tests <Miguelo Synth.so or Miguelo Synth.clap> [substring of the test names to run]");
    else
    {
       #ifdef CLAP_VERSION_MAJOR
        if ((clap::entry = static_cast<const clap_plugin_entry*> (dlsym (library, "clap_entry"))) != nullptr) clap::entry->init (argv[1]);
       #endif
        if (! isClap()) find<bool (void*)> ("ModuleEntry") (library);
        result = minitest::run (argc > 2 ? argv[2] : "");
    }
    std::filesystem::remove_all (folder);
    return result;
}
