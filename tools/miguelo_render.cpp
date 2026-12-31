// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Plays presets offline: writes audio, measures it, sets the level of whole banks, films the window.
//
//   miguelo_render [what] [with] [out]
//
//   what:  --preset NAME | --file x.miguelo | --bank x.miguelobank [--slot N]    default: Init, or all of the bank
//          --set id=value...   on top of the preset
//   with:  --midi song.mid | --phrase "48+55+60:2 -:1 62:0.5@0.6"                default: a phrase that suits the category
//          (keys:beats@velocity, - is a rest)    --bpm 120    --wheel 0.5    --tail 1.5 (seconds after the last note)
//   out:   --wav x.wav                one file, only for a single preset
//          --level -18                changes Main Volume in the bank file until every preset has this loudness (LUFS)
//          --frames x.rgb --fps 30 --zoom 1    the window as raw RGB pictures, - for the standard output
//
// One line of JSON per preset tells what was measured:
//   peak (dBFS), lufs, centre (Hz, of the spectrum), low (share of the energy below 150 Hz), width (sides against
//   middle, dB), attack (ms until the first note is at its loudest), cpu (share of one core)
#include "Arguments.h"
#include "gui/PluginEditor.h"
#include "support/Analysis.h"

#include <juce_audio_formats/juce_audio_formats.h>

#if JUCE_WINDOWS
 #include <fcntl.h>
 #include <io.h>
#endif

using namespace miguelo;

namespace
{
constexpr double kRate = 48000.0; // the loudness filter below is for this rate
constexpr int kBlock = 64;

struct Song
{
    juce::MidiBuffer events;                 // positions in samples
    int length = 0;                          // until the last event
    double bpm = 120.0;
};

/** Notes that suit a kind of sound, so that levels can be compared. */
juce::String phraseFor (const juce::String& category)
{
    if (category == "Bass")  return "36:0.5 36:0.25 36:0.25 48:0.5 36:0.5 39:0.5 36:0.5 34:1 31:1 36:3";
    if (category == "Lead")  return "72:1 75:0.5 79:1.5 77:0.5 75:0.5 74:1 70:1 72:2";
    if (category == "Pluck") return "60:0.25 67:0.25 72:0.25 75:0.25 79:0.25 75:0.25 72:0.25 67:0.25 58:0.25 65:0.25 70:0.25 74:0.25 77:0.25 74:0.25 70:0.25 65:0.25 60:2";
    if (category == "Pad")   return "48+60+63+67:6 44+60+63+68:6";
    if (category == "Keys")  return "48+60+64+67:1.5 48+60+64+67:0.5 45+60+64+69:1.5 45+60+64+69:0.5 41+60+65+69:2 43+59+62+67:2";
    if (category == "Arp")   return "48+60+63+67:8 44+56+60+63:4";
    if (category == "Chord") return "48:1 -:0.5 48:0.5 51:1 -:0.5 53:0.5 48:2";
    if (category == "FX")    return "60:8";
    if (category == "Drums") return "36:1 38:1 36:1 38:1 42:0.5 42:0.5 36:1";
    return "60:1 64:1 67:1 60+64+67:3";
}

Song songFromPhrase (const juce::String& phrase, double bpm)
{
    Song s;
    s.bpm = bpm;
    double beat = 0.0;
    auto at = [&] (double b) { return (int) std::lround (b * 60.0 / bpm * kRate); };
    for (const auto& token : juce::StringArray::fromTokens (phrase, " ", ""))
    {
        if (token.isEmpty()) continue;
        const double beats = token.fromFirstOccurrenceOf (":", false, false).getDoubleValue();
        const float velocity = token.contains ("@") ? token.fromFirstOccurrenceOf ("@", false, false).getFloatValue() : 0.8f;
        if (! token.startsWith ("-"))
            for (const auto& key : juce::StringArray::fromTokens (token.upToFirstOccurrenceOf (":", false, false), "+", ""))
            {
                s.events.addEvent (juce::MidiMessage::noteOn (1, key.getIntValue(), velocity), at (beat));
                s.events.addEvent (juce::MidiMessage::noteOff (1, key.getIntValue()), at (beat + 0.95 * beats));
            }
        beat += beats;
    }
    s.length = at (beat);
    return s;
}

bool songFromFile (const juce::File& file, Song& s)
{
    juce::FileInputStream in (file);
    juce::MidiFile midi;
    if (! in.openedOk() || ! midi.readFrom (in)) return false;
    juce::MidiMessageSequence tempos;
    midi.findAllTempoEvents (tempos);
    if (tempos.getNumEvents() > 0) s.bpm = 60.0 / tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote();
    midi.convertTimestampTicksToSeconds();
    for (int t = 0; t < midi.getNumTracks(); ++t)
        for (const auto* e : *midi.getTrack (t))
            if (! e->message.isMetaEvent())
            {
                const int position = (int) std::lround (e->message.getTimeStamp() * kRate);
                s.events.addEvent (e->message, position);
                s.length = std::max (s.length, position);
            }
    return true;
}

struct Playhead : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setIsPlaying (true);
        p.setTimeInSamples (sample);
        p.setPpqPosition ((double) sample / kRate * bpm / 60.0);
        return p;
    }
    double bpm = 120.0;
    int64_t sample = 0;
};

//==============================================================================
/** Integrated loudness, ITU-R BS.1770: K-weighting and the two gates. */
double loudness (const std::vector<float>& l, const std::vector<float>& r)
{
    auto weighted = [] (const std::vector<float>& x)
    {
        std::vector<double> y (x.begin(), x.end());
        const double stages[2][5] { { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 },
                                    { 1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621 } };
        for (const auto& c : stages)
        {
            double z1 = 0.0, z2 = 0.0;
            for (auto& v : y)
            {
                const double in = v;
                v = c[0] * in + z1;
                z1 = c[1] * in - c[3] * v + z2;
                z2 = c[2] * in - c[4] * v;
            }
        }
        return y;
    };
    const auto a = weighted (l), b = weighted (r);
    const size_t window = 19200, hop = 4800; // 400 ms, 75 % overlap
    std::vector<double> power;
    for (size_t i = 0; i + window <= a.size(); i += hop)
    {
        double p = 0.0;
        for (size_t k = i; k < i + window; ++k) p += a[k] * a[k] + b[k] * b[k];
        power.push_back (p / (double) window);
    }
    auto mean = [&power] (double gate)
    {
        double sum = 0.0;
        int count = 0;
        for (const double p : power)
            if (-0.691 + 10.0 * std::log10 (p + 1.0e-20) > gate) { sum += p; ++count; }
        return count > 0 ? -0.691 + 10.0 * std::log10 (sum / count) : -100.0;
    };
    return mean (std::max (-70.0, mean (-70.0) - 10.0));
}

struct Report
{
    double peak = 0.0, lufs = 0.0, centre = 0.0, low = 0.0, width = 0.0, attack = 0.0, cpu = 0.0;
    juce::String error; // empty: all went well
};

Report failure (const juce::String& why)
{
    Report r;
    r.error = why;
    return r;
}

Report measure (const std::vector<float>& l, const std::vector<float>& r, double cpu)
{
    using namespace analysis;
    Report m {};
    m.cpu = cpu;
    m.peak = toDb (std::max (peak (l), peak (r)));
    m.lufs = loudness (l, r);

    double mid = 0.0, side = 0.0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        mid += (double) (l[i] + r[i]) * (l[i] + r[i]);
        side += (double) (l[i] - r[i]) * (l[i] - r[i]);
    }
    m.width = 10.0 * std::log10 ((side + 1.0e-12) / (mid + 1.0e-12));

    double total = 0.0, weighted = 0.0, low = 0.0;
    constexpr size_t n = 8192;
    for (size_t start = 0; start + n <= l.size(); start += n)
    {
        std::vector<std::complex<double>> x (n);
        for (size_t i = 0; i < n; ++i) x[i] = { l[start + i] * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / n)), r[start + i] * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / n)) };
        fft (x);
        for (size_t k = 1; k < n; ++k)
        {
            const double hz = (double) std::min (k, n - k) * kRate / n, p = std::norm (x[k]);
            total += p;
            weighted += p * hz;
            if (hz < 150.0) low += p;
        }
    }
    m.centre = weighted / (total + 1.0e-20);
    m.low = low / (total + 1.0e-20);

    // Until the level first comes within 1 dB of the loudest moment of the first half second
    const size_t hop = 48;
    double top = 0.0;
    std::vector<double> levels;
    for (size_t i = 0; i + 4 * hop <= std::min (l.size(), (size_t) (0.5 * kRate)); i += hop)
    {
        levels.push_back (rms (l, i, 4 * hop) + rms (r, i, 4 * hop));
        top = std::max (top, levels.back());
    }
    for (size_t i = 0; i < levels.size(); ++i)
        if (levels[i] >= 0.89 * top) { m.attack = 1000.0 * (double) (i * hop) / kRate; break; }
    return m;
}

//==============================================================================
struct Options
{
    juce::String phrase, wav, frames;
    juce::File midi;
    double bpm = 120.0, tail = 1.5, fps = 30.0;
    float zoom = 1.0f;
    std::optional<float> wheel;
    std::vector<std::pair<int, float>> overrides;
};

Report play (const PresetInfo& preset, const Options& o)
{
    Song song;
    if (o.midi != juce::File()) songFromFile (o.midi, song);
    else song = songFromPhrase (o.phrase.isEmpty() ? phraseFor (preset.category) : o.phrase, o.bpm);

    auto synth = std::make_unique<MigueloProcessor>();
    Playhead head;
    head.bpm = song.bpm;
    synth->setPlayHead (&head);
    synth->setRateAndBufferSizeDetails (kRate, kBlock);
    auto& library = synth->getPresets(); // so that the window shows the name
    for (int i = 0; i < library.getNumPresets(); ++i)
        if (library.getPreset (i).name == preset.name && library.getPreset (i).bank == preset.bank) { library.load (i); break; }
    for (int i = 0; i < kNumParams; ++i)
        if (paramInfo (i).inPreset) synth->getParam (i).setValueNotifyingHost (synth->getParam (i).convertTo0to1 (preset.values[(size_t) i]));
    for (const auto& [index, value] : o.overrides) synth->setValue (index, value);
    synth->setModWheelFromGui (o.wheel.value_or (preset.modWheel.value_or (0.0f)));
    synth->prepareToPlay (kRate, kBlock);

    std::unique_ptr<MigueloEditor> editor;
    std::unique_ptr<juce::FileOutputStream> file;
    if (o.frames.isNotEmpty())
    {
        editor.reset (dynamic_cast<MigueloEditor*> (synth->createEditorAndMakeActive()));
        editor->setSize (juce::roundToInt (MigueloEditor::kBaseWidth * o.zoom), juce::roundToInt (MigueloEditor::kBaseHeight * o.zoom));
        if (o.frames != "-")
        {
            file = std::make_unique<juce::FileOutputStream> (juce::File::getCurrentWorkingDirectory().getChildFile (o.frames));
            if (! file->openedOk()) return failure ("cannot write " + o.frames);
            file->setPosition (0);
            file->truncate();
        }
       #if JUCE_WINDOWS
        else _setmode (_fileno (stdout), _O_BINARY); // pictures are not text
       #endif
    }
    auto film = [&]
    {
        editor->advance ((float) (1.0 / o.fps));
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds()).convertedToFormat (juce::Image::RGB);
        const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readOnly);
        std::vector<char> line ((size_t) image.getWidth() * 3);
        for (int y = 0; y < image.getHeight(); ++y)
        {
            for (int x = 0; x < image.getWidth(); ++x)
            {
                const auto c = pixels.getPixelColour (x, y);
                line[(size_t) x * 3] = (char) c.getRed();
                line[(size_t) x * 3 + 1] = (char) c.getGreen();
                line[(size_t) x * 3 + 2] = (char) c.getBlue();
            }
            if (file != nullptr) file->write (line.data(), line.size());
            else std::fwrite (line.data(), 1, line.size(), stdout);
        }
    };

    const int total = song.length + (int) (o.tail * kRate);
    std::vector<float> l ((size_t) total), r ((size_t) total);
    juce::AudioBuffer<float> audio (2, kBlock);
    int64_t ticks = 0;
    int framesDone = 0;
    for (int position = 0; position < total; position += kBlock)
    {
        const int n = std::min (kBlock, total - position);
        audio.setSize (2, n, false, false, true);
        juce::MidiBuffer midi;
        midi.addEvents (song.events, position, n, -position);
        head.sample = position;
        const auto before = juce::Time::getHighResolutionTicks();
        synth->processBlock (audio, midi);
        ticks += juce::Time::getHighResolutionTicks() - before;
        synth->update();
        std::copy_n (audio.getReadPointer (0), n, l.data() + position);
        std::copy_n (audio.getReadPointer (1), n, r.data() + position);
        while (editor != nullptr && framesDone / o.fps * kRate <= position) { film(); ++framesDone; }
    }
    if (editor != nullptr) synth->editorBeingDeleted (editor.get());
    synth->setPlayHead (nullptr);

    if (o.wav.isNotEmpty() && ! analysis::writeWav (o.wav.toStdString(), l, r, (int) kRate)) return failure ("cannot write " + o.wav);
    return measure (l, r, juce::Time::highResolutionTicksToSeconds (ticks) * kRate / total);
}

void print (const PresetInfo& p, const Report& m)
{
    std::fprintf (stderr, "%s", ("{\"name\": " + juce::JSON::toString (juce::var (p.name)) + ", \"category\": \"" + p.category + "\"").toRawUTF8());
    std::fprintf (stderr, ", \"peak\": %.1f, \"lufs\": %.1f, \"centre\": %.0f, \"low\": %.2f, \"width\": %.1f, \"attack\": %.0f, \"cpu\": %.3f}\n",
                  m.peak, m.lufs, m.centre, m.low, m.width, m.attack, m.cpu);
}

int fail (const juce::String& why)
{
    std::fprintf (stderr, "%s\n", why.toRawUTF8());
    return 1;
}
} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const auto args = getArguments (argc, argv);
    Options o;
    PresetInfo init;
    init.name = "Init";
    getDefaultValues (init.values.data());
    PresetList presets { init };
    juce::File bank;
    int slot = -1;
    std::optional<double> level;

    for (int i = 0; i < args.size(); ++i)
    {
        const auto key = args[i], value = args[++i];
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (value);
        if (key == "--phrase") o.phrase = value;
        else if (key == "--midi") { o.midi = file; if (Song s; ! songFromFile (file, s)) return fail ("cannot read " + value); }
        else if (key == "--bpm") o.bpm = value.getDoubleValue();
        else if (key == "--tail") o.tail = value.getDoubleValue();
        else if (key == "--wheel") o.wheel = value.getFloatValue();
        else if (key == "--wav") o.wav = file.getFullPathName();
        else if (key == "--frames") o.frames = value;
        else if (key == "--fps") o.fps = value.getDoubleValue();
        else if (key == "--zoom") o.zoom = value.getFloatValue();
        else if (key == "--slot") slot = value.getIntValue();
        else if (key == "--level") level = value.getDoubleValue();
        else if (key == "--set")
        {
            const int index = findParam (value.upToFirstOccurrenceOf ("=", false, false).toStdString());
            if (index < 0) return fail ("unknown parameter: " + value);
            o.overrides.emplace_back (index, textToValue (paramInfo (index), value.fromFirstOccurrenceOf ("=", false, false).toStdString()));
        }
        else if (key == "--file" || key == "--bank")
        {
            bool isBank = false;
            presets.clear();
            if (const auto result = PresetLibrary::readFile (file, presets, isBank); result.failed()) return fail (result.getErrorMessage());
            if (isBank) bank = file;
        }
        else if (key == "--preset")
        {
            const auto all = juce::SharedResourcePointer<PresetLibrary>()->getPresets();
            const auto found = std::find_if (all->begin(), all->end(), [&value] (const PresetInfo& p) { return p.name.equalsIgnoreCase (value); });
            if (found == all->end()) return fail ("unknown preset: " + value);
            presets = { *found };
        }
        else return fail ("unknown option: " + key);
    }
    if (slot >= 0 && slot < (int) presets.size() && ! level.has_value()) presets = { presets[(size_t) slot] };
    if (presets.size() > 1 && (o.wav.isNotEmpty() || o.frames.isNotEmpty())) return fail ("choose one preset with --slot");

    for (auto& p : presets)
    {
        auto m = play (p, o);
        if (m.error.isNotEmpty()) return fail (m.error);
        if (level.has_value())
        {
            // Nothing follows the volume, so one step gets there. Peaks stay below -1 dBFS.
            auto& volume = p.values[(size_t) mixerParam (MixMain)];
            const double change = std::min (*level - m.lufs, -1.0 - m.peak);
            volume = juce::jlimit (1.0f, 100.0f, std::round (mainPosition (mainGain (volume) * std::pow (10.0f, (float) change / 20.0f))));
            m = play (p, o);
        }
        print (p, m);
    }
    if (level.has_value() && bank != juce::File())
        if (const auto result = PresetLibrary::writeBank (bank, presets); result.failed()) return fail (result.getErrorMessage());
    return 0;
}
