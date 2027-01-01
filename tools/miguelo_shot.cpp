// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Offline screenshots of the plugin window, with sound running through it so that meters, scope and
// Miguelo are alive. No display or audio device needed.
//
//   miguelo_shot out.png [--scale 1.0] [--zoom 1.0] [--preset "Name"] [--init] [--set id=value]... [--lock id]...
//                [--notes 48,55,60] [--velocity 0.8] [--seconds 1.0] [--release 0.0] [--bend 0.5] [--wheel 0.3]
//                [--hover x,y] [--drag x,y,dx,dy] [--click x,y]... [--import file]...
//
//   --scale    pixels per point of the PNG
//   --zoom     size of the plugin window (1 = 1200 x 800)
//   --release  keep running this long after the notes were let go
//   --click    coordinates in the unzoomed 1200 x 800 layout; applied before the sound starts
#include "Arguments.h"
#include "gui/PluginEditor.h"

#include <juce_audio_utils/juce_audio_utils.h>

using namespace miguelo;

namespace
{
struct MouseSim
{
    juce::Component& root;

    void send (juce::Point<float> pos, juce::Point<float> dragBy, bool press)
    {
        auto* target = root.getComponentAt (pos);
        if (target == nullptr) { std::printf ("nothing at %g,%g\n", (double) pos.x, (double) pos.y); return; }
        const auto local = target->getLocalPoint (&root, pos);
        const auto now = juce::Time::getCurrentTime();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        auto event = [&] (juce::Point<float> p, juce::ModifierKeys mods, bool dragged)
        {
            return juce::MouseEvent (source, p, mods, juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                     juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                     target, target, now, local, now, 1, dragged);
        };
        target->mouseEnter (event (local, {}, false));
        if (! press) return;
        const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier);
        juce::Component::SafePointer<juce::Component> alive (target);
        target->mouseDown (event (local, left, false));
        for (int i = 1; i <= 10 && alive != nullptr && ! dragBy.isOrigin(); ++i)
            target->mouseDrag (event (local + dragBy * ((float) i / 10.0f), left, true));
        if (alive != nullptr && dragBy.isOrigin()) target->mouseUp (event (local, left, false));
    }
};

std::vector<float> numbers (const juce::String& s)
{
    std::vector<float> v;
    for (const auto& t : juce::StringArray::fromTokens (s, ",", "")) v.push_back (t.getFloatValue());
    return v;
}
} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    auto args = getArguments (argc, argv);
    if (args.isEmpty()) { std::puts ("usage: miguelo_shot out.png [options], see the source"); return 1; }

    MigueloProcessor processor;
    const double rate = 48000.0;
    const int block = 200; // 240 blocks per second
    processor.setRateAndBufferSizeDetails (rate, block);
    processor.prepareToPlay (rate, block);

    float scale = 1.0f, zoom = 1.0f, velocity = 0.8f, seconds = 1.0f, release = 0.0f;
    std::vector<float> notes;
    struct Mouse { juce::Point<float> pos, drag; bool press; };
    std::vector<Mouse> mouse;

    for (int i = 1; i < args.size(); ++i)
    {
        const auto key = args[i];
        if (key == "--init") { processor.getPresets().initPatch(); continue; }
        const auto value = args[++i];
        if (key == "--scale") scale = value.getFloatValue();
        else if (key == "--zoom") zoom = value.getFloatValue();
        else if (key == "--velocity") velocity = value.getFloatValue();
        else if (key == "--seconds") seconds = value.getFloatValue();
        else if (key == "--release") release = value.getFloatValue();
        else if (key == "--notes") notes = numbers (value);
        else if (key == "--bend") processor.setPitchBendFromGui (value.getFloatValue());
        else if (key == "--wheel") processor.setModWheelFromGui (value.getFloatValue());
        else if (key == "--hover") { const auto v = numbers (value); mouse.push_back ({ { v[0], v[1] }, {}, false }); }
        else if (key == "--click") { const auto v = numbers (value); mouse.push_back ({ { v[0], v[1] }, {}, true }); }
        else if (key == "--drag")  { const auto v = numbers (value); mouse.push_back ({ { v[0], v[1] }, { v[2], v[3] }, true }); }
        else if (key == "--set")
        {
            const int index = findParam (value.upToFirstOccurrenceOf ("=", false, false).toStdString());
            if (index < 0) { std::printf ("unknown parameter: %s\n", value.toRawUTF8()); return 1; }
            processor.setValue (index, textToValue (paramInfo (index), value.fromFirstOccurrenceOf ("=", false, false).toStdString()));
        }
        else if (key == "--lock")
        {
            const int index = findParam (value.toStdString());
            if (index < 0) { std::printf ("unknown parameter: %s\n", value.toRawUTF8()); return 1; }
            processor.getPresets().setLocked ({ index }, true);
        }
        else if (key == "--import")
        {
            PresetLibrary::Imported imported;
            const auto result = processor.getPresets().importFile (juce::File::getCurrentWorkingDirectory().getChildFile (value), imported);
            std::printf ("%s\n", result.wasOk() ? (juce::String (imported.count) + " in " + imported.file.getFullPathName()).toRawUTF8() : result.getErrorMessage().toRawUTF8());
        }
        else if (key == "--preset")
        {
            auto& presets = processor.getPresets();
            int found = -1;
            for (int p = 0; p < presets.getNumPresets(); ++p)
                if (presets.getPreset (p).name.equalsIgnoreCase (value)) found = p;
            if (found < 0) { std::printf ("unknown preset: %s\n", value.toRawUTF8()); return 1; }
            presets.load (found);
        }
        else { std::printf ("unknown option: %s\n", key.toRawUTF8()); return 1; }
    }

    std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorAndMakeActive());
    auto* editor = dynamic_cast<MigueloEditor*> (base.get());
    editor->setSize (juce::roundToInt (MigueloEditor::kBaseWidth * zoom), juce::roundToInt (MigueloEditor::kBaseHeight * zoom));
    editor->setVisible (true); // nothing can be clicked otherwise

    juce::AudioBuffer<float> audio (2, block);
    auto run = [&] (float time, juce::MidiBuffer midi)
    {
        const int blocks = juce::roundToInt (time * rate / block);
        for (int b = 0; b < blocks; ++b)
        {
            processor.processBlock (audio, midi);
            midi.clear();
            if (b % 4 == 3) editor->advance (4.0f * (float) (block / rate));
        }
    };

    run (0.1f, {});
    MouseSim sim { *editor };
    for (const auto& m : mouse)
    {
        sim.send (m.pos * zoom, m.drag * zoom, m.press);
        run (0.05f, {});
    }

    juce::MidiBuffer on, off;
    for (float n : notes)
    {
        on.addEvent (juce::MidiMessage::noteOn (1, (int) n, velocity), 0);
        off.addEvent (juce::MidiMessage::noteOff (1, (int) n), 0);
    }
    run (seconds, on);
    if (release > 0.0f) run (release, off);

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (args[0]);
    file.deleteFile();
    juce::FileOutputStream out (file);
    const bool ok = out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out);
    std::printf ("%s %dx%d\n", ok ? file.getFullPathName().toRawUTF8() : "write failed", image.getWidth(), image.getHeight());

    base.reset();
    return ok ? 0 : 1;
}
