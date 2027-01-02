// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The Audio Unit as a Mac's hosts see it: through Apple's functions. pluginval asks JUCE's host for the values, and that one
// remembers old ones now and then.
// Usage: miguelo_au_tests <Miguelo Synth.component> [substring of the test names to run]
#include "support/MiniTest.h"

#import <AudioToolbox/AudioToolbox.h>
#import <Foundation/Foundation.h>

#include <atomic>
#include <memory>
#include <random>
#include <thread>

namespace
{
AudioComponent component = nullptr;

/** Registers the component for this process only. It does not have to be installed, and one that is does not get in the way. */
AudioComponent registerComponent (const char* path)
{
    NSURL* place = [NSURL fileURLWithPath: [NSFileManager.defaultManager stringWithFileSystemRepresentation: path length: strlen (path)]];
    CFBundleRef bundle = CFBundleCreate (nullptr, (__bridge CFURLRef) place); // stays loaded
    if (bundle == nullptr) return nullptr;
    NSArray* units = (__bridge NSArray*) CFBundleGetValueForInfoDictionaryKey (bundle, CFSTR ("AudioComponents"));
    void* factory = CFBundleGetFunctionPointerForName (bundle, (__bridge CFStringRef) units.firstObject[@"factoryFunction"]);
    if (factory == nullptr) return nullptr;
    const AudioComponentDescription description { kAudioUnitType_MusicDevice, 'Test', 'Migu', 0, 0 };
    return AudioComponentRegister (&description, CFSTR ("Traful: Test"), 1, reinterpret_cast<AudioComponentFactoryFunction> (factory));
}

struct Unit
{
    struct Param { AudioUnitParameterID id; float min, max; std::string name; };

    Unit()
    {
        AudioComponentInstanceNew (component, &au);
        AudioUnitInitialize (au);
        UInt32 size = 0;
        AudioUnitGetPropertyInfo (au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, nullptr);
        std::vector<AudioUnitParameterID> ids (size / sizeof (AudioUnitParameterID));
        AudioUnitGetProperty (au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids.data(), &size);
        for (const auto id : ids)
        {
            AudioUnitParameterInfo info {};
            size = sizeof (info);
            AudioUnitGetProperty (au, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &info, &size);
            params.push_back ({ id, info.minValue, info.maxValue, [(__bridge NSString*) info.cfNameString UTF8String] });
            if ((info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0) CFRelease (info.cfNameString);
        }
    }
    ~Unit()
    {
        AudioUnitUninitialize (au);
        AudioComponentInstanceDispose (au);
    }

    float get (const Param& p) const
    {
        AudioUnitParameterValue value = NAN;
        AudioUnitGetParameter (au, p.id, kAudioUnitScope_Global, 0, &value);
        return value;
    }
    void set (const Param& p, float share) const { AudioUnitSetParameter (au, p.id, kAudioUnitScope_Global, 0, p.min + share * (p.max - p.min), 0); }
    std::vector<float> values() const
    {
        std::vector<float> all;
        for (const auto& p : params) all.push_back (get (p));
        return all;
    }

    void choosePreset (SInt32 number) const
    {
        const AUPreset preset { number, CFSTR ("") };
        AudioUnitSetProperty (au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &preset, sizeof (preset));
    }
    std::string presetName() const
    {
        AUPreset preset {};
        UInt32 size = sizeof (preset);
        AudioUnitGetProperty (au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &preset, &size);
        return [CFBridgingRelease (preset.presetName) UTF8String];
    }

    NSDictionary* save() const
    {
        CFPropertyListRef state = nullptr;
        UInt32 size = sizeof (state);
        AudioUnitGetProperty (au, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &state, &size);
        return CFBridgingRelease (state);
    }
    void restore (NSDictionary* state) const
    {
        CFPropertyListRef list = (__bridge CFPropertyListRef) state;
        AudioUnitSetProperty (au, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &list, sizeof (list));
    }

    AudioUnit au = nullptr;
    std::vector<Param> params;
};

void runMainLoop (double seconds) { CFRunLoopRunInMode (kCFRunLoopDefaultMode, seconds, false); }

/** Does the work of a host on a thread of its own, while the main thread runs the plugin's timers. This is how it is wherever
    macOS runs the plugin in a process of its own. */
template <typename Work>
void besideTheMainLoop (Work&& work)
{
    std::atomic<bool> done { false };
    std::thread host ([&] { @autoreleasepool { work(); } done = true; });
    while (! done) runMainLoop (0.01);
    host.join();
}
} // namespace

TEST_CASE ("audio unit: a host may open the first one of all on a thread of its own") // so this test has to be the first, too
{
    std::unique_ptr<const Unit> unit;
    besideTheMainLoop ([&] { unit = std::make_unique<const Unit>(); });
    runMainLoop (0.1);

    // JUCE took that thread for the one that gets the messages: each of these waited for itself, and no menu closed any more
    const auto start = CFAbsoluteTimeGetCurrent();
    for (SInt32 number = 1; number <= 5; ++number) unit->choosePreset (number);
    CHECK_LT (CFAbsoluteTimeGetCurrent() - start, 0.2);
}

TEST_CASE ("audio unit: the parameters of the first version keep their places in the list")
{
    // Logic and GarageBand find their automation by these places. What later versions add has to come after them
    constexpr size_t first = 253;
    const Unit unit;
    REQUIRE (unit.params.size() >= first);
    CHECK (unit.params[0].name == "Osc A1 Wave");
    uint64_t sum = 14695981039346656037u; // FNV-1a
    for (size_t i = 0; i < first; ++i) sum = (sum ^ unit.params[i].id) * 1099511628211u;
    CHECK (sum == 0x7351f8fbfbcb8425u);
}

TEST_CASE ("audio unit: a state comes back exactly, also on a thread of its own")
{
    const Unit unit;
    int wrong = 0;
    besideTheMainLoop ([&]
    {
        std::mt19937 random (7);
        std::uniform_real_distribution<float> share (0.0f, 1.0f);
        for (const auto& p : unit.params) unit.set (p, share (random));
        for (const auto& p : unit.params)
        {
            const float before = unit.get (p);
            NSDictionary* state = unit.save();
            unit.set (p, share (random));
            unit.restore (state);
            if (const float after = unit.get (p); ! (std::abs (after - before) <= 1.0e-5f * std::abs (p.max - p.min)))
                if (++wrong == 1) INFO ("%s: %g instead of %g", p.name.c_str(), after, before);
        }
    });
    CHECK (wrong == 0);
}

TEST_CASE ("audio unit: the host's list has all the factory sounds, the later ones after the 128 of the first version")
{
    const Unit unit;
    CFArrayRef list = nullptr;
    UInt32 size = sizeof (list);
    AudioUnitGetProperty (unit.au, kAudioUnitProperty_FactoryPresets, kAudioUnitScope_Global, 0, &list, &size);
    REQUIRE (list != nullptr);
    CHECK (CFArrayGetCount (list) == 136);
    CFRelease (list);

    const struct { SInt32 number; const char* name; } some[] { { 0, "Acid Banana" }, { 127, "Peel Snare" }, { 128, "Gliding Ape" }, { 135, "Slow Smoke" } };
    for (const auto& preset : some)
    {
        unit.choosePreset (preset.number);
        CHECK (unit.presetName() == preset.name);
        runMainLoop (0.1); // by then the plugin has told the host which one it plays
        CHECK (unit.presetName() == preset.name);
    }
}

TEST_CASE ("audio unit: a preset that the host chooses is there at once, and in the state that it saves then")
{
    const Unit unit, other;
    const SInt32 numbers[] { 3, 40, 77, 120, 40 };
    std::vector<std::vector<float>> sounds;
    for (const auto number : numbers) { unit.choosePreset (number); sounds.push_back (unit.values()); }
    CHECK (sounds[0] != sounds[1] && sounds[1] == sounds[4]);

    int late = 0, old = 0;
    besideTheMainLoop ([&]
    {
        for (size_t i = 0; i < std::size (numbers); ++i)
        {
            unit.choosePreset (numbers[i]);
            NSDictionary* state = unit.save();
            late += unit.values() != sounds[i];
            other.restore (state);
            old += other.values() != sounds[i];
        }
    });
    CHECK (late == 0);
    CHECK (old == 0);
}

TEST_CASE ("audio unit: a setting that was saved in the host keeps its name")
{
    const Unit unit;
    unit.choosePreset (40);
    NSMutableDictionary* setting = [unit.save() mutableCopy];
    setting[@kAUPresetNameKey] = @"My warm lead";
    unit.restore (setting);
    CHECK (unit.presetName() == "My warm lead");
    runMainLoop (0.1);
    CHECK (unit.presetName() == "My warm lead");
}

TEST_CASE ("audio unit: a host may ask for the name of the preset at any moment")
{
    const Unit unit;
    std::atomic<bool> done { false };
    std::atomic<int> nameless { 0 }, asked { 0 };
    std::vector<std::thread> hosts;
    for (int i = 0; i < 3; ++i)
        hosts.emplace_back ([&]
        {
            while (! done)
            {
                AUPreset preset {};
                UInt32 size = sizeof (preset);
                AudioUnitGetProperty (unit.au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &preset, &size);
                nameless += preset.presetName == nullptr || CFStringGetLength (preset.presetName) == 0;
                if (preset.presetName != nullptr) CFRelease (preset.presetName);
                ++asked;
            }
        });
    for (int round = 0; round < 3000; ++round)
    {
        unit.choosePreset (round % 128);
        if (round % 100 == 0) runMainLoop (0.001);
    }
    done = true;
    for (auto& host : hosts) host.join();
    CHECK (nameless == 0);
    CHECK (asked > 0);
}

int main (int argc, char** argv)
{
    @autoreleasepool
    {
        // Never touch the presets and settings of whoever runs this
        NSString* folder = [NSTemporaryDirectory() stringByAppendingPathComponent: [@"miguelo-tests-" stringByAppendingString: NSUUID.UUID.UUIDString]];
        setenv ("MIGUELO_USER_DIR", folder.fileSystemRepresentation, 1);

        if (argc > 1) component = registerComponent (argv[1]);
        if (component == nullptr) { std::puts ("usage: miguelo_au_tests <Miguelo Synth.component> [substring of the test names to run]"); return 2; }
        const int result = minitest::run (argc > 2 ? argv[2] : "");
        [NSFileManager.defaultManager removeItemAtPath: folder error: nil];
        return result;
    }
}
