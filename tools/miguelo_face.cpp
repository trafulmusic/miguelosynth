// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Offline portraits of Miguelo: every mood, their motion, the application icon and what a frame costs.
// No display or audio device needed.
//
//   miguelo_face sheet out.png                 every mood on his real stage, with labels
//   miguelo_face strip <mood> out.png [ms]     8 frames of one mood, that many milliseconds apart (default 90)
//   miguelo_face icon  out.png [size]          the application icon (default 1024)
//   miguelo_face time                          average milliseconds to paint a frame
#include "Arguments.h"
#include "gui/character/MigueloPainter.h"
#include "gui/character/MigueloStage.h"

#include <juce_gui_basics/juce_gui_basics.h>

using namespace miguelo;

namespace
{
constexpr float kFrameTime = 1.0f / 60.0f;

/** What somebody plays to get him into a mood. */
struct Scene
{
    const char* name;
    Mood mood;
    float seconds;                  // until he has settled
    SoundFeatures sound;            // held as long as the scene lasts
    int pokes = 0;                  // clicks on his belly at the end
};

SoundFeatures sound (float level, float rate, float brightness, int note = 60, int held = 1)
{
    SoundFeatures f;
    f.level = level;
    f.notesPerSecond = rate;
    f.brightness = brightness;
    f.lastNote = note;
    f.heldNotes = f.activeNotes = held;
    f.lastVelocity = 0.65f;
    f.mids = 0.8f;
    return f;
}

std::vector<Scene> allScenes()
{
    const SoundFeatures silence;
    auto with = [] (SoundFeatures f, auto&& change) { change (f); return f; };
    return {
        { "Happy",     Mood::Happy,     4.6f,  silence },
        { "Greeting",  Mood::Happy,     1.9f,  silence },
        { "Bored",     Mood::Bored,     12.0f, silence },
        { "Sleepy",    Mood::Sleepy,    17.0f, silence },
        { "Asleep",    Mood::Asleep,    31.0f, silence },
        { "Singing",   Mood::Singing,   2.6f,  sound (0.65f, 2.0f, 0.45f) },
        { "Bass face", Mood::BassFace,  2.6f,  with (sound (0.75f, 2.0f, 0.10f, 33), [] (auto& f) { f.bass = 0.85f; }) },
        { "High note", Mood::HighNote,  2.6f,  sound (0.60f, 0.8f, 0.75f, 92) },
        { "Euphoric",  Mood::Euphoric,  2.8f,  sound (0.85f, 2.0f, 0.60f, 72, 6) },
        { "Angry",     Mood::Angry,     2.8f,  with (sound (0.85f, 4.0f, 0.70f, 40), [] (auto& f) { f.distortion = 0.9f; }) },
        { "Dizzy",     Mood::Dizzy,     3.0f,  sound (0.60f, 18.0f, 0.60f) },
        { "Dreamy",    Mood::Dreamy,    4.0f,  with (sound (0.38f, 0.3f, 0.30f, 57, 3), [] (auto& f) { f.space = 0.8f; }) },
        { "Cool",      Mood::Cool,      3.1f,  with (sound (0.60f, 3.0f, 0.40f), [] (auto& f) { f.modWheel = 0.7f; }) },
        { "Sweating",  Mood::Sweating,  3.0f,  with (sound (0.60f, 5.0f, 0.50f, 64, 3), [] (auto& f) { f.activeNotes = 16; f.voiceLoad = 1.0f; }) },
        { "Surprised", Mood::Surprised, 5.0f,  with (sound (0.90f, 0.5f, 0.60f), [] (auto& f) { f.lastVelocity = 1.0f; }) },
        { "Scared",    Mood::Scared,    2.6f,  with (sound (1.00f, 2.0f, 0.60f), [] (auto& f) { f.clipping = 1.0f; }) },
        { "Tickled",   Mood::Tickled,   4.0f,  silence, 3 },
        { "Annoyed",   Mood::Annoyed,   4.0f,  silence, 8 },
        { "Bend down", Mood::Singing,   2.6f,  with (sound (0.65f, 2.0f, 0.30f), [] (auto& f) { f.pitchBend = -1.0f; }) },
        { "Bend up",   Mood::Singing,   2.6f,  with (sound (0.65f, 2.0f, 0.70f), [] (auto& f) { f.pitchBend = 1.0f; }) }
    };
}

/** Miguelo on stage, with somebody playing a scene. */
class Performance
{
public:
    Performance (const Scene& s, int width, int height) : scene (s)
    {
        stage.setSize (width, height);
        for (int i = 0; i < SoundFeatures::kScopeSize; ++i)
        {
            const float t = juce::MathConstants<float>::twoPi * 3.0f * (float) i / (float) SoundFeatures::kScopeSize;
            for (int k = 1; k < 9; ++k) scene.sound.scope[(size_t) i] += std::sin ((float) k * t) / std::pow ((float) k, 2.4f - 1.4f * s.sound.brightness);
        }
        // Surprise needs some silence first
        const bool waits = s.mood == Mood::Surprised;
        run (s.seconds - (waits ? 0.28f : 0.0f), ! waits);
        if (waits) run (0.28f, true);
        for (int i = 0; i < s.pokes; ++i)
        {
            poke();
            run (0.2f, true);
        }
        if (s.mood == Mood::Annoyed) run (0.8f, true);
    }

    void run (float seconds, bool isPlaying)
    {
        for (int i = 0; i < juce::roundToInt (seconds / kFrameTime); ++i) advance (isPlaying);
    }

    void advance (bool isPlaying)
    {
        SoundFeatures f;
        f.silentFor = time;
        if (isPlaying && scene.sound.level > 0.0f)
        {
            f = scene.sound;
            nextNote -= kFrameTime;
            if (nextNote <= 0.0f)
            {
                f.newNotes = scene.sound.heldNotes;
                nextNote += 1.0f / scene.sound.notesPerSecond;
            }
        }
        stage.advance (f, kFrameTime);
        time += kFrameTime;
    }

    void poke()
    {
        const auto belly = juce::Point<float> (0.48f * (float) stage.getWidth(), 0.6f * (float) stage.getHeight());
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent click (juce::Desktop::getInstance().getMainMouseSource(), belly, juce::ModifierKeys::leftButtonModifier,
                                      juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                      juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &stage, &stage, now, belly, now, 1, false);
        stage.mouseDown (click);
    }

    void paint (juce::Image& screen, float scale)
    {
        juce::Graphics g (screen);
        g.addTransform (juce::AffineTransform::scale (scale));
        stage.paintEntireComponent (g, true);
    }
    juce::Image picture (float scale) { return stage.createComponentSnapshot (stage.getLocalBounds(), true, scale); }
    Mood mood() const                 { return stage.getMood(); }

private:
    Scene scene;
    MigueloStage stage;
    float time = 0.0f, nextNote = 0.0f;
};

int save (const juce::Image& image, const juce::String& path)
{
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (path);
    file.deleteFile();
    juce::FileOutputStream out (file);
    const bool ok = out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out);
    std::printf ("%s %dx%d\n", ok ? file.getFullPathName().toRawUTF8() : "write failed", image.getWidth(), image.getHeight());
    return ok ? 0 : 1;
}

/** Pictures side by side with a caption below each. */
class ContactSheet
{
public:
    ContactSheet (int numPictures, int numColumns, int width, int height)
        : columns (numColumns), cellWidth (width + kGap), cellHeight (height + kGap + kCaption),
          image (juce::Image::ARGB, columns * cellWidth + kGap, ((numPictures + columns - 1) / columns) * cellHeight + kGap, true, juce::SoftwareImageType()), g (image)
    {
        g.fillAll (colours::banana);
    }
    void add (const juce::Image& picture, const juce::String& caption)
    {
        const int x = kGap + (count % columns) * cellWidth, y = kGap + (count / columns) * cellHeight;
        g.drawImageAt (picture, x, y);
        drawLabel (g, caption, juce::Rectangle<int> (x, y + picture.getHeight(), picture.getWidth(), kCaption).toFloat(), FontWeight::SemiBold, 15.0f, colours::ink);
        ++count;
    }
    int save (const juce::String& path) const { return ::save (image, path); }

private:
    static constexpr int kGap = 10, kCaption = 20;
    int columns, cellWidth, cellHeight, count = 0;
    juce::Image image;
    juce::Graphics g;
};

int makeSheet (const juce::String& path)
{
    const auto scenes = allScenes();
    ContactSheet sheet ((int) scenes.size(), 5, 390, 293);
    int missed = 0;
    for (const auto& scene : scenes)
    {
        Performance p (scene, 390, 293);
        if (p.mood() != scene.mood) std::printf ("%s: he is %s (%d)\n", scene.name, moodName (p.mood()), ++missed);
        sheet.add (p.picture (1.0f), scene.name);
    }
    return sheet.save (path) + missed;
}

int makeStrip (const juce::String& mood, const juce::String& path, float milliseconds)
{
    for (const auto& scene : allScenes())
    {
        if (! mood.equalsIgnoreCase (scene.name)) continue;
        Performance p (scene, 390, 293);
        ContactSheet sheet (8, 4, 390, 293);
        for (int i = 0; i < 8; ++i)
        {
            sheet.add (p.picture (1.0f), juce::String (scene.name) + " +" + juce::String (juce::roundToInt ((float) i * milliseconds)) + " ms");
            p.run (0.001f * milliseconds, true);
        }
        return sheet.save (path);
    }
    std::printf ("no such mood: %s\n", mood.toRawUTF8());
    return 1;
}

/** Waving at whoever looks for him in the dock, the stem poking out of the frame. */
int makeIcon (const juce::String& path, int size)
{
    juce::Image image (juce::Image::ARGB, size, size, true, juce::SoftwareImageType());
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale ((float) size / 1024.0f));
        const juce::Rectangle<float> tile (72.0f, 104.0f, 880.0f, 880.0f);
        juce::Path frame, visible;
        frame.addRoundedRectangle (tile, 200.0f);
        visible.addRoundedRectangle (tile, 200.0f);
        visible.addRectangle (0.0f, 0.0f, 1024.0f, 600.0f);

        g.setColour (juce::Colour (0xfff2812f));
        g.fillPath (frame);
        g.saveState();
        g.reduceClipRegion (frame);
        juce::Path burst;
        for (int i = 0; i < 11; ++i)
        {
            const float angle = juce::MathConstants<float>::twoPi * ((float) i + 0.1f) / 11.0f;
            burst.addPieSegment (tile.withSizeKeepingCentre (1500.0f, 1500.0f), angle, angle + 0.285f, 0.0f);
        }
        g.setColour (juce::Colour (0xfff7a03c));
        g.fillPath (burst);
        g.restoreState();

        MigueloPose pose;
        pose.leftArm = { 276.0f, 322.0f, 0.8f, 0.05f, 1.0f, 1.5f };
        pose.rightArm = { 536.0f, 580.0f };
        pose.squash = 0.20f; // chubby, so that all of the stem fits
        pose.tilt = 0.05f;
        pose.bend = 0.05f;
        pose.mouthOpen = 1.25f;
        pose.mouthWidth = 1.1f;
        pose.smile = 0.2f;
        for (auto* eye : { &pose.leftEye, &pose.rightEye }) eye->size = 1.12f;
        for (auto* brow : { &pose.leftBrow, &pose.rightBrow }) brow->raise = 6.0f;
        pose.blush = 0.8f;
        g.reduceClipRegion (visible);
        constexpr float unit = 2.2f;
        drawMiguelo (g, { 512.0f - 418.0f * unit, 560.0f - 330.0f * unit, kSheetSize * unit, kSheetSize * unit }, pose);
    }
    return save (image, path);
}

/** Paints like the plugin's window does and reports what it costs. */
int measureTime()
{
    constexpr int width = 380, height = 300, frames = 240;
    juce::Image screen (juce::Image::RGB, 2 * width, 2 * height, true, juce::SoftwareImageType());
    double total = 0.0;
    const auto scenes = allScenes();
    for (const auto& scene : scenes)
    {
        Performance p (scene, width, height);
        double thinking = 0.0, painting = 0.0;
        for (int i = 0; i < frames; ++i)
        {
            const double start = juce::Time::getMillisecondCounterHiRes();
            p.advance (true);
            const double middle = juce::Time::getMillisecondCounterHiRes();
            p.paint (screen, 2.0f);
            thinking += middle - start;
            painting += juce::Time::getMillisecondCounterHiRes() - middle;
        }
        std::printf ("%-10s  %.3f ms to move, %.2f ms to paint\n", scene.name, thinking / frames, painting / frames);
        total += (thinking + painting) / frames;
    }
    std::printf ("average     %.2f ms per frame (%d x %d at scale 2)\n", total / (double) scenes.size(), width, height);
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::SharedResourcePointer<Typefaces> typefaces;
    const auto args = getArguments (argc, argv);
    if (args[0] == "sheet" && args.size() == 2) return makeSheet (args[1]);
    if (args[0] == "strip" && args.size() >= 3) return makeStrip (args[1], args[2], args.size() > 3 ? args[3].getFloatValue() : 90.0f);
    if (args[0] == "icon" && args.size() >= 2) return makeIcon (args[1], args.size() > 2 ? juce::jlimit (16, 4096, args[2].getIntValue()) : 1024);
    if (args[0] == "time") return measureTime();
    std::puts ("usage: miguelo_face sheet out.png | strip <mood> out.png [ms] | icon out.png [size] | time");
    return 1;
}
