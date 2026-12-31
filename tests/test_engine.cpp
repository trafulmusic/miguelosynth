// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The whole synth: notes, voices, performance controls, blocks, sample rates, robustness.
#include "engine/Engine.h"
#include "support/Analysis.h"
#include "support/MiniTest.h"

#include <memory>

using namespace miguelo;
using namespace analysis;

namespace
{
/** An engine with the Init patch and everything it has played so far. */
struct Rig
{
    explicit Rig (double sampleRate = 48000.0) : rate (sampleRate)
    {
        getDefaultValues (v.data());
        e->prepare (rate, 512);
    }

    float& operator[] (int param) { return v[(size_t) param]; }

    /** Keys, with the patch as it is now, like in a plugin's block. */
    void on (int note, float velocity = 1.0f) { e->setParams (v.data()); e->noteOn (note, velocity); }
    void off (int note)                       { e->setParams (v.data()); e->noteOff (note); }

    /** Plays on, in blocks of one size. Returns where the new part starts. */
    size_t play (double seconds, int block = 256)
    {
        const size_t start = l.size(), n = (size_t) std::lround (seconds * rate);
        l.resize (start + n);
        r.resize (start + n);
        for (size_t i = 0; i < n; i += (size_t) block)
        {
            const int size = (int) std::min ((size_t) block, n - i);
            e->setParams (v.data(), size);
            e->process (l.data() + start + i, r.data() + start + i, size);
        }
        return start;
    }

    /** In the middle of a block, what the host's automation does: this knob goes to a position in so many samples. */
    void move (int param, float position, int samples)
    {
        v[(size_t) param] = normalisedToValue (paramInfo (param), position);
        e->moveParam (v.data(), param, samples);
    }

    double level (size_t start) const { return toDb (rms (l, start)); }

    /** Pitch as a MIDI note, from the strongest line near the expected one. */
    double pitch (size_t start, size_t n, double near) const
    {
        double best = 0.0, where = near;
        for (double step : { 0.1, 0.01 })
        {
            const double centre = where;
            best = 0.0;
            for (int k = -12; k <= 12; ++k)
            {
                const double note = centre + k * step, a = toneAmplitude (l, start, n, 440.0 * std::exp2 ((note - 69.0) / 12.0), rate);
                if (a > best) { best = a; where = note; }
            }
        }
        return where;
    }

    double rate;
    std::array<float, (size_t) kNumParams> v {};
    const std::unique_ptr<Engine> e = std::make_unique<Engine>();
    std::vector<float> l, r;
};

/** Level of the octave around this frequency, in dB. */
double octaveLevel (const std::vector<float>& x, size_t start, double rate, double centre)
{
    constexpr size_t size = 8192;
    double power = 0.0;
    size_t frames = 0;
    for (; start + size <= x.size(); start += size, ++frames)
    {
        std::vector<std::complex<double>> f (size);
        for (size_t i = 0; i < size; ++i) f[i] = (double) x[start + i] * (0.5 - 0.5 * std::cos (2.0 * analysis::kPi * (double) i / (double) size));
        fft (f);
        for (size_t k = 1; k < size / 2; ++k)
            if (const double hz = (double) k * rate / (double) size; hz >= centre / std::sqrt (2.0) && hz < centre * std::sqrt (2.0)) power += std::norm (f[k]);
    }
    return 10.0 * std::log10 (power / (double) frames + 1.0e-20);
}

/** Largest bend of the waveform from one sample to the next: a click stands out. */
double roughest (const std::vector<float>& x, size_t from)
{
    double worst = 0.0;
    for (size_t i = from + 2; i < x.size(); ++i) worst = std::max (worst, std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]));
    return worst;
}
} // namespace

TEST_CASE ("engine: silent until played, and again after the note")
{
    Rig s;
    s.play (0.2);
    CHECK (peak (s.l) == 0.0 && peak (s.r) == 0.0);
    s.on (60);
    const auto note = s.play (0.2);
    CHECK_GT (s.level (note), -30.0);
    s.off (60);
    s.play (0.2);
    CHECK (peak (s.l, s.play (0.1)) == 0.0);
    CHECK (s.e->telemetry().activeNotes.load() == 0);
}

TEST_CASE ("engine: Init is one saw in tune at a healthy level")
{
    Rig s;
    double mean = 0.0;
    for (int k = 0; k < 12; ++k)
    {
        s.on (57 + k);
        const auto start = s.play (0.25);
        const double off = s.pitch (start, 12000, 57 + k) - (57 + k);
        CHECK_NEAR (off, 0.0, 0.05); // the drift puts every note up to 3 cents off
        mean += off / 12.0;
        s.off (57 + k);
        s.play (0.02);
    }
    CHECK_NEAR (mean, 0.0, 0.025);
    INFO ("one note peaks at %.1f dBFS", toDb (peak (s.l)));
    CHECK_LT (toDb (peak (s.l)), -8.0);
    CHECK_GT (toDb (peak (s.l)), -16.0);
}

TEST_CASE ("engine: Main Volume is a fader, its gain is the square of its position")
{
    const auto level = [] (float position)
    {
        Rig s;
        s[mixerParam (MixMain)] = position;
        s.on (57);
        s.play (0.3);
        return toDb (rms (s.l, 4800, 4800));
    };
    const double full = level (100.0f);
    CHECK_NEAR (level (50.0f), full - 12.04, 0.05);
    CHECK_NEAR (level (25.0f), full - 24.08, 0.05);
    CHECK_LT (level (0.0f), -120.0);
    CHECK_NEAR (mainPosition (mainGain (37.0f)), 37.0f, 1.0e-3f);
}

TEST_CASE ("engine: the first note after loading sounds like any other")
{
    Rig first, later;
    for (Rig* rig : { &first, &later })
        for (const auto& [param, value] : { std::pair (mixerParam (MixMain), 4.0f), std::pair (distParam (DistOn), 1.0f), std::pair (distParam (DistAmount), 90.0f),
                                            std::pair (eqParam (EqOn), 1.0f), std::pair (eqParam (EqBass), 15.0f),
                                            std::pair (compParam (CmpOn), 1.0f), std::pair (compParam (CmpThreshold), -35.0f) })
            (*rig)[param] = value;
    const size_t start = later.play (1.0);
    first.on (60);
    later.on (60);
    first.play (0.1);
    const size_t note = later.play (0.1);
    CHECK (start == 0 && note == 48000);

    double difference = 0.0;
    for (size_t i = 0; i < first.l.size(); ++i) difference = std::max (difference, std::abs ((double) first.l[i] - later.l[note + i]));
    CHECK_LT (toDb (difference), toDb (peak (first.l)) - 50.0);
}

TEST_CASE ("engine: never more notes than the polyphony, and the newest win")
{
    Rig s;
    s[globalParam (GloPolyphony)] = 4.0f;
    for (int n = 0; n < 9; ++n)
    {
        s.on (40 + 3 * n, 0.8f);
        s.play (0.03);
        CHECK (s.e->telemetry().activeNotes.load() == std::min (n + 1, 4));
    }
    const auto low = s.e->telemetry().soundingKeys[0].load(), high = s.e->telemetry().soundingKeys[1].load();
    for (int n = 0; n < 9; ++n)
    {
        const int key = 40 + 3 * n;
        CHECK ((((key < 64 ? low : high) >> (key % 64)) & 1) == (n >= 5 ? 1u : 0u));
    }
}

TEST_CASE ("engine: taking the voice of a sounding note does not click")
{
    Rig s;
    s[oscParam (0, OscWave)] = (float) Wave::Sine;
    s[globalParam (GloPolyphony)] = 1.0f;
    s.on (57);
    const auto start = s.play (0.2) + 4800;
    const double size = peak (s.l, start);
    for (int k = 0; k < 20; ++k)
    {
        s.on (k % 2 == 0 ? 60 : 57);
        s.play (0.0531);
    }
    // A sine that starts at zero bends the curve by its slope, a cut-off one jumps by up to its size
    CHECK_LT (roughest (s.l, start) / size, 1.5 * 6.283185307 * 262.0 / s.rate);
}

TEST_CASE ("engine: Mono Legato changes the pitch without a new attack, and goes back to the key still held")
{
    Rig s;
    s[globalParam (GloMonoLegato)] = 1.0f;
    s.on (57);
    s.play (0.2);
    s.on (64);
    CHECK_NEAR (s.pitch (s.play (0.3), 14000, 64.0), 64.0, 0.05);
    CHECK (s.e->telemetry().activeNotes.load() == 1);
    s.off (64);
    CHECK_NEAR (s.pitch (s.play (0.3), 14000, 57.0), 57.0, 0.05);
    s.off (57);
    s.play (0.2);
    CHECK (s.e->telemetry().activeNotes.load() == 0);

    for (const bool overlapping : { true, false })
    {
        Rig d;
        d[globalParam (GloMonoLegato)] = 1.0f;
        d[ampEnvParam (0, AmpDecay)] = 200.0f;
        d[ampEnvParam (0, AmpSustain)] = 0.0f;
        d.on (57);
        d.play (0.5); // has died away
        if (! overlapping) d.off (57);
        d.on (60);
        const double level = d.level (d.play (0.05));
        if (overlapping) CHECK_LT (level, -90.0);
        else             CHECK_GT (level, -40.0);
    }
}

TEST_CASE ("engine: a chord that is held while Mono Legato comes on leaves nothing behind")
{
    Rig s;
    for (int note : { 60, 64, 67 }) s.on (note);
    s.play (0.1);
    s[globalParam (GloMonoLegato)] = 1.0f; // another preset, or automation
    s.play (0.1);
    CHECK (s.e->telemetry().heldNotes.load() == 1);
    for (int note : { 60, 64, 67 }) s.off (note);
    s.play (0.3);
    CHECK (s.e->telemetry().heldNotes.load() == 0);
    CHECK (peak (s.l, s.play (0.1)) == 0.0);
}

TEST_CASE ("engine: with Mono Legato, lifting the pedal does not go back to a key that ends as well")
{
    Rig s;
    s[globalParam (GloMonoLegato)] = 1.0f;
    s[ampEnvParam (0, AmpRelease)] = 2000.0f;
    s.e->setParams (s.v.data());
    s.e->sustainPedal (true);
    for (int note : { 72, 60, 67, 64 })
    {
        s.on (note);
        s.play (0.05);
    }
    for (int note : { 72, 60, 67, 64 }) s.off (note);
    s.play (0.1);
    s.e->sustainPedal (false);
    const auto tail = s.play (0.4);
    CHECK_NEAR (s.pitch (tail + 2000, 12000, 64.0), 64.0, 0.06);
    CHECK (s.e->telemetry().heldNotes.load() == 0);
}

TEST_CASE ("engine: Mono Legato slides to the velocity of the new key as well")
{
    for (const float portamento : { 0.0f, 400.0f })
    {
        Rig s;
        s[globalParam (GloMonoLegato)] = 1.0f;
        s[globalParam (GloPortaTime)] = portamento;
        s[mixerParam (MixPartA)] = 0.0f;
        s[miscParam (0, MiscSource)] = (float) ModSource::Velocity;
        s[miscParam (0, MiscDest1)] = (float) ModDest::MixAB;
        s[miscParam (0, MiscAmount1)] = 100.0f;
        s.on (57, 0.2f);
        const double soft = s.level (s.play (0.2) + 2000);
        s.on (57 + 12, 0.8f);
        const double middle = s.level (s.play (0.2) + 4800), loud = s.level (s.play (0.3) + 4800);
        CHECK_NEAR (loud - soft, 12.0, 0.8); // four times
        if (portamento == 0.0f) CHECK_NEAR (middle, loud, 0.5);
        else                    CHECK (middle > soft + 4.0 && middle < loud - 2.0);
        s.off (57 + 12);
        s.play (0.5);
        CHECK_NEAR (s.level (s.play (0.2)), soft, 0.8); // the first key is still down
    }
}

TEST_CASE ("engine: Portamento glides between held keys, and in Slide mode always")
{
    for (const auto mode : { PortaMode::Normal, PortaMode::Slide })
        for (const bool overlapping : { true, false })
        {
            Rig s;
            s[globalParam (GloPortaTime)] = 1000.0f;
            s[globalParam (GloPortaMode)] = (float) mode;
            s[globalParam (GloPolyphony)] = 1.0f;
            s.on (45);
            s.play (0.1);
            if (! overlapping) { s.off (45); s.play (0.05); }
            s.on (57);
            const auto start = s.play (1.4);
            const bool glides = overlapping || mode == PortaMode::Slide;
            const double early = s.pitch (start + 1000, 3000, glides ? 45.5 : 57.0);
            if (glides) CHECK_LT (early, 48.0);
            else        CHECK_NEAR (early, 57.0, 0.1);
            CHECK_NEAR (s.pitch (start + 52000, 14000, 57.0), 57.0, 0.06);
        }
}

TEST_CASE ("engine: the pedal holds notes until it is lifted")
{
    Rig s;
    s.on (60);
    s.e->sustainPedal (true);
    s.off (60);
    CHECK_GT (s.level (s.play (0.3)), -30.0);
    s.on (60); // again, still held by the pedal: one note, not two
    s.play (0.05);
    CHECK (s.e->telemetry().heldNotes.load() == 1);
    s.e->sustainPedal (false);
    CHECK (s.e->telemetry().heldNotes.load() == 1); // the key is down
    s.off (60);
    s.play (0.2);
    CHECK_LT (s.level (s.play (0.1)), -100.0);
}

TEST_CASE ("engine: the pitch wheel covers its range")
{
    for (const int range : { 1, 2, 12, 24 })
        for (const float bend : { -1.0f, 1.0f })
        {
            Rig s;
            s[globalParam (GloBendRange)] = (float) range;
            s.on (60);
            s.e->pitchBend (bend);
            CHECK_NEAR (s.pitch (s.play (0.35) + 1000, 15000, 60.0 + bend * (float) range), 60.0 + bend * (float) range, 0.05);
        }
}

TEST_CASE ("engine: Solo plays one part only")
{
    auto tone = [] (Rig& s, double note) { return toDb (toneAmplitude (s.l, s.l.size() - 12000, 12000, 440.0 * std::exp2 ((note - 69.0) / 12.0), s.rate)); };
    for (int solo = 0; solo < 3; ++solo)
    {
        Rig s;
        for (int o : { 0, 2 }) { s[oscParam (o, OscVoices)] = 1.0f; s[oscParam (o, OscWave)] = (float) Wave::Sine; }
        s[oscParam (2, OscOctave)] = 1.0f;
        s[globalParam (GloSolo)] = (float) solo;
        s.on (60);
        s.play (0.4);
        CHECK ((tone (s, 60.0) > -40.0) == (solo != 2));
        CHECK ((tone (s, 72.0) > -40.0) == (solo != 1));
    }
}

TEST_CASE ("engine: while the amp envelopes are linked, part B plays the one of part A")
{
    struct Sound { std::vector<float> samples; double tail; };
    auto play = [] (bool linked, float release) // of part B by its own settings
    {
        Rig s;
        s[oscParam (0, OscVoices)] = 0.0f;
        s[oscParam (2, OscVoices)] = 1.0f;
        s[oscParam (2, OscRetrig)] = 1.0f;
        const float slow[] { 30.0f, 200.0f, 60.0f, 150.0f }, own[] { 5.0f, 90.0f, 20.0f, release };
        for (int q = 0; q < kAmpStride; ++q)
        {
            s[ampEnvParam (0, q)] = slow[q];
            s[ampEnvParam (1, q)] = own[q];
        }
        s[kAmpLinkParam] = linked ? 1.0f : 0.0f;
        s.on (57);
        s.play (0.4);
        s.off (57);
        s.play (0.3);
        return Sound { s.l, s.e->tailSeconds() };
    };
    const auto linked = play (true, 700.0f), other = play (true, 20.0f), own = play (false, 700.0f);
    CHECK (rms (linked.samples) > 0.01);
    CHECK (linked.samples == other.samples && linked.samples != own.samples); // its own settings make no difference
    CHECK_NEAR (linked.tail, 0.15, 1.0e-3);
    CHECK_NEAR (own.tail, 0.7, 1.0e-3);

    // Both parts with the same oscillator are twice as loud all the way, not only while they are held
    auto parts = [] (float b)
    {
        Rig s;
        s[oscParam (2, OscVoices)] = 1.0f;
        for (int o : { 0, 2 }) s[oscParam (o, OscRetrig)] = 1.0f;
        s[ampEnvParam (0, AmpAttack)] = 40.0f;
        s[kAmpLinkParam] = 1.0f;
        s[mixerParam (MixPartB)] = b;
        s.on (57);
        s.play (0.2);
        s.off (57);
        s.play (0.2);
        return s.l;
    };
    const auto one = parts (0.0f), two = parts (100.0f);
    const double factor = 1.0 + 100.0 / (double) paramInfo (mixerParam (MixPartA)).def;
    double worst = 0.0;
    for (size_t i = 0; i < one.size(); ++i) worst = std::max (worst, std::abs (two[i] - factor * one[i]));
    CHECK_LT (worst, 1.0e-3);
}

TEST_CASE ("engine: the arpeggiator plays the held keys in time and stops with them")
{
    Rig s;
    s[arpParam (ArpOn)] = 1.0f;
    Transport t;
    t.bpm = 150.0;
    s.e->setTransport (t);
    for (int n : { 48, 52, 55 }) s.on (n);
    s.play (2.0);
    const double steps = 2.0 * 150.0 / 60.0 / kTempoDivisions[(size_t) arpDivision ((int) s[arpParam (ArpDivision)])].quarterNotes;
    CHECK_NEAR (s.e->telemetry().noteOnCount.load(), steps, 1.0);
    for (int n : { 48, 52, 55 }) s.off (n);
    s.play (0.5);
    CHECK_LT (s.level (s.play (0.2)), -100.0);

    // Switching it on and off with keys down leaves nothing hanging
    for (int n : { 48, 52 }) s.on (n);
    s.play (0.1);
    s[arpParam (ArpOn)] = 0.0f;
    s.play (0.1);
    for (int n : { 48, 52 }) s.off (n);
    s.play (0.5);
    CHECK_LT (s.level (s.play (0.2)), -100.0);
}

TEST_CASE ("engine: a pedal from before the arpeggiator does not cut its notes")
{
    Rig s;
    s[arpParam (ArpModeSel)] = (float) ArpMode::StepChord;
    s[arpParam (ArpDivision)] = 0.0f; // the longest steps
    s[arpParam (ArpGate)] = 100.0f;
    s.e->setParams (s.v.data());
    s.e->sustainPedal (true);
    s.on (60);
    s.play (0.05);
    s.off (60);
    s[arpParam (ArpOn)] = 1.0f;
    s.on (60);
    s.play (0.1);
    CHECK (s.e->telemetry().heldNotes.load() == 1);
    s.e->sustainPedal (false);
    s.play (0.02);
    CHECK (s.e->telemetry().heldNotes.load() == 1);
}

TEST_CASE ("engine: a chord that begins just when the arpeggiator goes off is complete")
{
    for (const auto mode : { ArpMode::Up, ArpMode::StepChord })
    {
        Rig s;
        s[arpParam (ArpOn)] = 1.0f;
        s[arpParam (ArpModeSel)] = (float) mode;
        s[arpParam (ArpGate)] = 100.0f;
        for (int note : { 60, 64, 67 }) s.on (note);
        s.play (0.7);
        for (int note : { 60, 64, 67 }) s.off (note);
        s[arpParam (ArpOn)] = 0.0f;
        for (int note : { 60, 64, 67 }) s.on (note);
        s.play (0.1);
        CHECK (s.e->telemetry().heldNotes.load() == 3);
        for (int note : { 60, 64, 67 }) s.off (note);
        s.play (0.3);
        CHECK (s.e->telemetry().heldNotes.load() == 0);
    }
}

TEST_CASE ("engine: a Free LFO in sync stands where the song is")
{
    Rig s;
    s[lfoParam (0, LfoTrig)] = (float) LfoTrigger::Free;
    s[lfoParam (0, LfoSync)] = 1.0f;
    s[lfoParam (0, LfoWaveform)] = (float) LfoWave::Sine;
    s[lfoParam (0, LfoGain)] = 100.0f;
    const double cycle = kTempoDivisions[(size_t) s[lfoParam (0, LfoDivision)]].quarterNotes;
    s.on (60);
    for (const double where : { 0.25, 0.75, 0.5, 0.0 })
    {
        Transport t;
        t.playing = true;
        t.ppq = cycle * (100.0 + where);
        s.e->setTransport (t);
        s.play (16.0 / s.rate);
        CHECK_NEAR (s.e->telemetry().lfo[0].load(), 0.5 * std::sin (6.283185307 * where), 0.015);
    }
}

TEST_CASE ("engine: any block size gives the same sound")
{
    auto render = [] (const std::vector<int>& blocks)
    {
        Rig s;
        s[oscParam (0, OscVoices)] = 3.0f;
        s[oscParam (1, OscVoices)] = 2.0f;
        s[oscParam (1, OscOctave)] = -1.0f;
        s[filterParam (0, FltType)] = (float) FilterType::LowPass;
        s[filterParam (0, FltCutoff)] = 2500.0f;
        s[ampEnvParam (0, AmpDecay)] = 300.0f;
        s[ampEnvParam (0, AmpSustain)] = 40.0f;
        s[delayParam (DlyOn)] = 1.0f;
        for (int n : { 48, 55, 64 }) s.on (n, 0.9f);
        size_t k = 0;
        while (s.l.size() < 48000) s.play (blocks[k++ % blocks.size()] / s.rate, 4096);
        s.l.resize (48000);
        return s.l;
    };
    const auto reference = render ({ 512 });
    for (const auto& blocks : std::vector<std::vector<int>> { { 64 }, { 480 }, { 1024 }, { 1, 37, 200, 16, 333 }, { 5 } })
    {
        auto x = render (blocks);
        for (size_t i = 0; i < x.size(); ++i) x[i] -= reference[i];
        const double difference = toDb (rms (x) / rms (reference));
        INFO ("blocks of %d%s: %.1f dB", blocks[0], blocks.size() > 1 ? " and others" : "", difference);
        CHECK_LT (difference, -35.0);
    }
}

TEST_CASE ("engine: the same sound at every sample rate and quality")
{
    auto level = [] (double rate, Quality quality, double& pitch)
    {
        Rig s (rate);
        s[globalParam (GloQuality)] = (float) quality;
        s[filterParam (0, FltType)] = (float) FilterType::LowPass;
        s[filterParam (0, FltCutoff)] = 3000.0f;
        s[filterParam (0, FltReso)] = 40.0f;
        s.on (57);
        s.play (0.1);
        const auto start = s.play (0.5);
        pitch = s.pitch (start, (size_t) (0.4 * rate), 57.0);
        return s.level (start);
    };
    double pitch = 0.0;
    const double reference = level (48000.0, Quality::Standard, pitch);
    for (const double rate : { 22050.0, 32000.0, 44100.0, 88200.0, 96000.0, 176400.0, 192000.0, 384000.0 })
        for (const auto quality : { Quality::Eco, Quality::Standard, Quality::Ultra })
        {
            const double l = level (rate, quality, pitch);
            CHECK_NEAR (l, reference, 0.5);
            CHECK_NEAR (pitch, 57.0, 0.05);
        }

    // A hat: the distortion folds what is up there down to where the ear is good
    auto folded = [] (double rate, int octave)
    {
        Rig s (rate);
        s[oscParam (0, OscWave)] = (float) Wave::Noise;
        s[filterParam (0, FltType)] = (float) FilterType::HighPass;
        s[filterParam (0, FltSlope)] = 1.0f;
        s[filterParam (0, FltCutoff)] = 9000.0f;
        s[distParam (DistOn)] = 1.0f;
        s[distParam (DistTypeSel)] = (float) DistType::Decimate;
        s[distParam (DistAmount)] = 13.5f;
        s.on (60);
        s.play (0.05);
        const auto start = s.play (1.0);
        return octaveLevel (s.l, start, rate, octave);
    };
    for (const int octave : { 2000, 4000, 8000 })
    {
        const double at48 = folded (48000.0, octave), at96 = folded (96000.0, octave), at192 = folded (192000.0, octave);
        INFO ("Decimate, octave around %d Hz: %.1f dB at 48 kHz, %.1f at 96, %.1f at 192", octave, at48, at96, at192);
        CHECK_NEAR (at96, at48, 1.0);
        CHECK_NEAR (at192, at48, 1.5);
    }
}

TEST_CASE ("engine: an export has the best quality whatever the patch says")
{
    enum { Live, Export, LateExport };
    auto play = [] (int how, Quality quality)
    {
        Rig s;
        s[oscParam (0, OscRetrig)] = 1.0f;
        s[filterParam (0, FltType)] = (float) FilterType::LowPass;
        s[filterParam (0, FltDrive)] = 80.0f;
        s[globalParam (GloQuality)] = (float) quality;
        s.e->forceUltra (how == Export);
        s.e->setParams (s.v.data());
        s.e->prepare (s.rate, 512);
        if (how == LateExport) s.e->forceUltra (true); // the host says so only when it is about to start
        s.on (81);
        s.play (0.1);
        return s.l;
    };
    const auto ultra = play (Live, Quality::Ultra);
    CHECK (play (Live, Quality::Eco) != ultra);
    for (const int how : { Export, LateExport })
        for (const auto quality : { Quality::Eco, Quality::Ultra }) CHECK (play (how, quality) == ultra);

    // At a rate where all qualities are the same, nothing happens to a note that sounds
    Rig s;
    s.rate = 192000.0;
    s.e->setParams (s.v.data());
    s.e->prepare (s.rate, 512);
    s.on (60);
    s.play (0.05);
    s.e->forceUltra (true);
    s.play (0.05);
    CHECK (s.e->telemetry().activeNotes.load() == 1);
}

TEST_CASE ("engine: tells how long the sound lasts")
{
    for (int kind = 0; kind < 8; ++kind)
    {
        Rig s;
        s[ampEnvParam (0, AmpRelease)] = 200.0f;
        if (kind & 1)
        {
            s[delayParam (DlyOn)] = 1.0f;
            s[delayParam (DlyFeedback)] = 60.0f;
            s[delayParam (DlyMix)] = 50.0f;
        }
        if (kind & 2)
        {
            s[reverbParam (RevOn)] = 1.0f;
            s[reverbParam (RevSize)] = 40.0f;
            s[reverbParam (RevMix)] = 50.0f;
        }
        if (kind & 4)
        {
            s[chorusParam (ChoOn)] = 1.0f;
            s[chorusParam (ChoFeedback)] = 90.0f;
        }
        s.on (57);
        s.play (0.5);
        const double loud = peak (s.l);
        s.off (57);
        const double tail = s.e->tailSeconds();
        s.play (tail);
        const double rest = toDb (peak (s.l, s.play (0.2)) / loud);
        INFO ("%s%s%s: %.1f s, then %.0f dB", kind & 4 ? "chorus " : "", kind & 1 ? "delay " : "", kind & 2 ? "reverb " : "", tail, std::max (-200.0, rest));
        CHECK_LT (rest, -55.0);
        CHECK_LT (tail, 25.0);
    }
}

TEST_CASE ("engine: All Sound Off ends the tails too, and the next note plays")
{
    Rig s;
    s[ampEnvParam (0, AmpRelease)] = 3000.0f;
    s[reverbParam (RevOn)] = 1.0f;
    s.on (57);
    s.play (0.5);
    s.e->allSoundOff();
    s.play (0.05);
    CHECK_LT (peak (s.l, s.play (0.3)), 1.0e-9);
    s.on (57);
    CHECK_GT (s.level (s.play (0.2)), -30.0);
}

TEST_CASE ("engine: a note right after All Sound Off does not bring the old sound back, and its pedal counts")
{
    for (const double later : { 0.0, 0.003, 0.03 })
    {
        Rig s;
        s[oscParam (0, OscWave)] = (float) Wave::Sine;
        s[reverbParam (RevOn)] = 1.0f;
        s[ampEnvParam (0, AmpRelease)] = 5000.0f;
        s.on (45);
        s.play (0.5);
        s.off (45);
        s.e->allSoundOff();
        s.e->sustainPedal (true);
        s.play (later, 48);
        s[ampEnvParam (0, AmpRelease)] = 5.0f;
        s.on (81);
        s.play (0.1);
        s.off (81);
        const auto start = s.play (0.3);
        INFO ("%.0f ms later: old note %.0f dBFS, new one held by the pedal %.0f dBFS", 1000.0 * later, toDb (toneAmplitude (s.l, start, 12000, 110.0, s.rate)), toDb (toneAmplitude (s.l, start, 12000, 880.0, s.rate)));
        CHECK_LT (toneAmplitude (s.l, start, 12000, 110.0, s.rate), 1.0e-4);
        CHECK_GT (toneAmplitude (s.l, start, 12000, 880.0, s.rate), 0.05);
    }
}

TEST_CASE ("engine: a pedal that is down stays down after All Sound Off")
{
    Rig s;
    s.e->sustainPedal (true);
    s.play (0.1);
    s.e->allSoundOff();
    s.play (0.1);
    s.on (57);
    s.off (57);
    s.play (0.1);
    CHECK (s.e->telemetry().heldNotes.load() == 1);
    s.e->sustainPedal (false);
    s.play (0.1);
    CHECK (s.e->telemetry().heldNotes.load() == 0);
}

TEST_CASE ("engine: a whole note of echo comes on the beat down to 30 bpm")
{
    for (double bpm : { 120.0, 60.0, 45.0, 30.0 })
    {
        Rig s;
        s[ampEnvParam (0, AmpRelease)] = 0.0f;
        s[delayParam (DlyOn)] = 1.0f;
        s[delayParam (DlyMix)] = 100.0f;
        s[delayParam (DlyDivL)] = (float) (kNumStepDivisions - 1);
        Transport t;
        t.bpm = bpm;
        s.e->setTransport (t);
        s.on (69);
        s.play (0.05);
        s.off (69);
        s.play (240.0 / bpm);
        const auto echo = std::find_if (s.l.begin(), s.l.end(), [] (float x) { return std::fabs (x) > 1.0e-3f; });
        INFO ("%.0f bpm: %.3f s", bpm, (double) (echo - s.l.begin()) / s.rate);
        CHECK_NEAR ((double) (echo - s.l.begin()) / s.rate, 240.0 / bpm, 0.002);
    }
}

TEST_CASE ("engine: the wheel keeps its place when the host starts and stops")
{
    Rig s;
    s.e->modWheel (0.7f);
    s.e->reset();
    s.e->prepare (44100.0, 128);
    s.play (0.01);
    CHECK_NEAR (s.e->telemetry().modWheel.load(), 0.7f, 1.0e-6f);
}

TEST_CASE ("engine: turning a control while a note sounds does not click")
{
    const std::pair<int, float> moves[] { { oscParam (0, OscVolume), 0.0f }, { oscParam (0, OscPan), -100.0f }, { mixerParam (MixPartA), 100.0f }, { mixerParam (MixMain), 0.0f },
                                          { filterParam (0, FltCutoff), 300.0f }, { reverbParam (RevMix), 100.0f }, { delayParam (DlyMix), 100.0f }, { chorusParam (ChoMix), 100.0f },
                                          { eqParam (EqBass), 15.0f }, { compParam (CmpGain), 6.0f } };
    for (const auto& [param, to] : moves)
    {
        Rig s;
        s[oscParam (0, OscWave)] = (float) Wave::Sine;
        for (int fx : { reverbParam (RevOn), delayParam (DlyOn), chorusParam (ChoOn), eqParam (EqOn), compParam (CmpOn) }) s[fx] = 1.0f;
        s[filterParam (0, FltType)] = (float) FilterType::LowPass;
        s[filterParam (0, FltCutoff)] = 5000.0f;
        for (int mix : { reverbParam (RevMix), delayParam (DlyMix), chorusParam (ChoMix) }) s[mix] = 0.0f;
        s.on (57);
        s.play (0.5);
        const auto start = s.play (0.2);
        const double before = roughest (s.l, start) + 1.0e-4;
        const float from = s[param];
        for (int k = 0; k < 4; ++k)
        {
            s[param] = k % 2 == 0 ? to : from;
            s.play (0.1);
        }
        const double after = roughest (s.l, start);
        if (after > 8.0 * before) INFO ("%s", paramInfo (param).name.c_str());
        CHECK_LT (after, 8.0 * before); // a jump of the level by its own size would give a few hundred
    }
}

TEST_CASE ("engine: a switch while a note sounds does not click")
{
    struct Switch { int param; float to; FilterType type; };
    const Switch switches[] { { filterParam (0, FltInput), (float) FilterInput::None, FilterType::Bypass }, { filterParam (0, FltInput), (float) FilterInput::PartB, FilterType::Bypass },
                              { globalParam (GloSolo), (float) Solo::PartB, FilterType::Bypass }, { oscParam (0, OscInvert), 1.0f, FilterType::Bypass }, { oscParam (0, OscVoices), 0.0f, FilterType::Bypass },
                              { filterParam (0, FltType), (float) FilterType::HighPass, FilterType::LowPass }, { filterParam (0, FltSlope), 0.0f, FilterType::LowPass },
                              { kAmpLinkParam, 1.0f, FilterType::Bypass } };
    for (const auto& [param, to, type] : switches)
    {
        Rig s;
        for (int o : { 0, 2 }) s[oscParam (o, OscWave)] = (float) Wave::Sine;
        s[oscParam (2, OscVoices)] = 1.0f;
        s[oscParam (2, OscNote)] = 7.0f;
        s[mixerParam (MixPartA)] = s[mixerParam (MixPartB)] = 50.0f;
        s[filterParam (0, FltType)] = (float) type;
        s[filterParam (0, FltSlope)] = 1.0f;
        s[filterParam (0, FltCutoff)] = 300.0f;
        if (param == kAmpLinkParam) s[ampEnvParam (1, AmpSustain)] = 50.0f;
        s.on (45);
        s.play (0.5);
        const auto start = s.play (0.2);
        const double before = roughest (s.l, start);
        const float from = s[param];
        for (int k = 0; k < 8; ++k)
        {
            s[param] = k % 2 == 0 ? to : from;
            s.play (0.0513);
        }
        const double after = roughest (s.l, start);
        INFO ("%-16s %5.1f times as rough", paramInfo (param).name.c_str(), after / before);
        CHECK_LT (after, 12.0 * before); // within one control block it would be 40 and more
    }
}

TEST_CASE ("engine: a connection made by hand while a note sounds does not go through what was left in its amount")
{
    const auto pitchOf = [] (const Rig& s) { return std::fabs (s.e->telemetry().modulation[(size_t) ModDest::PitchA].load()); };
    struct Case { int amount, dest, source; };
    for (const auto& c : { Case { lfoParam (0, LfoAmount1), lfoParam (0, LfoDest1), -1 }, Case { lfoParam (1, LfoAmount2), lfoParam (1, LfoDest2), -1 },
                           Case { modEnvParam (0, MenvAmount2), modEnvParam (0, MenvDest2), -1 }, Case { modEnvParam (1, MenvAmount1), modEnvParam (1, MenvDest1), -1 },
                           Case { miscParam (0, MiscAmount1), miscParam (0, MiscDest1), -1 }, Case { miscParam (3, MiscAmount2), miscParam (3, MiscDest2), miscParam (3, MiscSource) } })
        for (const int wait : { 0, 128 }) // the lists may come a block after the amount
        {
            Rig s;
            for (int l = 0; l < 2; ++l) { s[lfoParam (l, LfoWaveform)] = (float) LfoWave::Pulse; s[lfoParam (l, LfoRate)] = 0.1f; s[modEnvParam (l, MenvSustain)] = 100.0f; }
            for (int row = 0; row < kNumMiscSlots; ++row) s[miscParam (row, MiscSource)] = (float) ModSource::Velocity;
            if (c.source >= 0) { s[c.source] = 0.0f; s[c.dest] = (float) ModDest::PitchA; }
            s[c.amount] = 100.0f;
            s.on (60);
            s.play (0.3);
            CHECK (pitchOf (s) == 0.0f);

            s.e->bringIn (c.amount);
            s[c.amount] = 10.0f;
            if (wait > 0) s.play (wait / s.rate, wait);
            s[c.source >= 0 ? c.source : c.dest] = (float) (c.source >= 0 ? (int) ModSource::Velocity : (int) ModDest::PitchA);
            float most = 0.0f;
            for (int i = 0; i < 100; ++i) { s.play (16.0 / s.rate, 16); most = std::max (most, pitchOf (s)); }
            const float now = pitchOf (s);
            CHECK_GT (now, 0.01f);
            CHECK_LT (most, now * 1.001f);
        }
}

TEST_CASE ("engine: a song that makes a connection finds its amount where it is, also one that is on its way")
{
    const int amount = miscParam (0, MiscAmount1), dest = miscParam (0, MiscDest1);
    const auto pitchOf = [] (const Rig& s) { return s.e->telemetry().modulation[(size_t) ModDest::PitchA].load(); };
    for (const bool isCurve : { false, true }) // or one jump, as with a program
    {
        Rig made, makes;
        for (auto* s : { &made, &makes })
        {
            (*s)[miscParam (0, MiscSource)] = (float) ModSource::Velocity;
            (*s)[amount] = 100.0f;
        }
        made[dest] = (float) ModDest::PitchA;
        makes.e->bringIn (miscParam (1, MiscAmount1)); // another one that never comes
        float last = 0.0f;
        for (int block = 0; block < 100; ++block)
        {
            if (block == 20) for (auto* s : { &made, &makes }) s->on (60);
            if (isCurve || block == 50) for (auto* s : { &made, &makes }) (*s)[amount] = isCurve ? 100.0f - (float) block : 10.0f;
            if (block == 50) makes[dest] = (float) ModDest::PitchA;
            for (auto* s : { &made, &makes }) s->play (64.0 / s->rate, 64);
            if (block >= 50) CHECK (pitchOf (makes) == pitchOf (made));
            last = pitchOf (made);
        }
        CHECK_GT (last, 0.01f);
    }
}

TEST_CASE ("engine: steps, accents and restarted LFOs do not click")
{
    enum { Gate, Accent, Restart };
    for (const int kind : { Gate, Accent, Restart })
    {
        Rig s;
        s[oscParam (0, OscWave)] = (float) Wave::Sine;
        s.on (45);
        const double steady = roughest (s.l, s.play (0.3) + 4800);
        s.off (45);
        s.play (0.2);

        s[mixerParam (MixPartA)] = kind == Restart ? 50.0f : 0.0f;
        s[miscParam (0, MiscSource)] = (float) (kind == Gate ? ModSource::StepVelocity : ModSource::Velocity);
        s[miscParam (0, MiscDest1)] = (float) ModDest::MixA;
        s[miscParam (0, MiscAmount1)] = kind == Restart ? 0.0f : 100.0f;
        s[globalParam (GloMonoLegato)] = kind == Accent ? 1.0f : 0.0f;
        s[arpParam (ArpSync)] = 0.0f; // the arpeggiator is off, but its steps run
        s[arpParam (ArpTimeMs)] = 51.3f;
        s[arpParam (ArpWrap)] = 2.0f;
        s[arpStepParam (1, StepVelocity)] = 0.0f;
        s[lfoParam (0, LfoTrig)] = (float) LfoTrigger::Mono;
        s[lfoParam (0, LfoRate)] = 3.0f;
        s[lfoParam (0, LfoSync)] = 0.0f;
        s[lfoParam (0, LfoGain)] = 100.0f;
        s[lfoParam (0, LfoDest1)] = (float) ModDest::MixA;
        s[lfoParam (0, LfoAmount1)] = kind == Restart ? 100.0f : 0.0f;

        s.on (45);
        const auto start = s.play (0.1);
        for (int k = 0; k < 8; ++k)
        {
            if (kind != Gate) s.on (46 + k, kind == Accent ? (k % 2 == 0 ? 0.1f : 1.0f) : 0.001f);
            s.play (0.0713);
        }
        const double after = roughest (s.l, start);
        INFO ("%-8s %5.1f times as rough", kind == Gate ? "gate" : kind == Accent ? "accents" : "restarts", after / steady);
        CHECK_LT (after, 110.0 * steady); // within one control block it would be 200 and more
    }
}

TEST_CASE ("engine: automation is a line at every block size, not a staircase")
{
    for (const int param : { oscParam (0, OscVolume), filterParam (0, FltCutoff), mixerParam (MixMain) })
        for (const int block : { 64, 512, 1024, 2048 })
        {
            Rig s;
            s[oscParam (0, OscWave)] = (float) Wave::Sine;
            s[filterParam (0, FltType)] = (float) FilterType::LowPass;
            const auto& info = paramInfo (param);
            s[param] = normalisedToValue (info, 0.4f);
            s.on (83);
            s.play (0.1);
            const size_t start = s.l.size();
            for (int k = block; k <= 24000; k += block) // the host tells where the value is at the end of the block
            {
                s[param] = normalisedToValue (info, 0.4f + 0.5f * (float) k / 24000.0f);
                s.play (block / s.rate, block);
            }
            const double noise = besideTone (s.l, start + 2048, s.rate, 987.8, 40.0);
            INFO ("%s, blocks of %d: %.1f dB beside the tone", info.name.c_str(), block, noise);
            CHECK_LT (noise, -80.0);
        }
}

TEST_CASE ("engine: a move within a block is a straight line of knob positions, also right after a jump")
{
    const int volume = oscParam (0, OscVolume), cutoff = filterParam (0, FltCutoff);
    struct Move { int start; float position; int samples; };
    auto play = [&] (int param, float start, const std::vector<Move>& moves)
    {
        Rig s;
        s[filterParam (0, FltType)] = (float) (param == cutoff ? FilterType::LowPass : FilterType::Bypass);
        s[param] = normalisedToValue (paramInfo (param), start);
        s.on (57);
        s.play (0.1);
        const auto from = s.l.size();
        for (const auto& m : moves)
        {
            s.play ((double) (m.start + (int) (from - s.l.size())) / s.rate);
            s.move (param, m.position, m.samples);
        }
        s.play (0.2);
        return std::vector<float> (s.l.begin() + (long) from, s.l.end());
    };
    const auto full = play (volume, 1.0f, {});
    for (const auto& [start, samples] : { std::pair { 0.2f, 4800 }, { 0.7f, 1200 } }) // the second one glides to where the line is
    {
        const auto x = play (volume, start, { { 0, 0.2f, 0 }, { 0, 0.8f, samples }, { 6400, 0.3f, 0 } });
        for (int t = 64; t < 8000; t += 160)
        {
            const double line = t < 6400 ? std::min (0.8, 0.2 + 0.6 * t / samples) : 0.3, away = t < 6400 ? start - 0.2 : 0.5;
            const double glide = away * std::max (0.0, 1.0 - (t % 6400) / 576.0); // 12 ms
            CHECK_NEAR (gainAt (x, full, (size_t) t), line + glide, glide > 0.0 ? 0.03 : 0.01);
        }
    }
    // Two pieces of one line, of which the first one has begun late: the second one is no jump, and the glide ends when it should
    const auto late = play (volume, 0.7f, { { 0, 0.2f, 0 }, { 15, 0.21f, 80 }, { 80, 0.210125f, 1 }, { 80, 0.8f, 4720 } });
    for (int t = 640; t < 4800; t += 160) CHECK_NEAR (gainAt (late, full, (size_t) t), 0.2 + 0.6 * t / 4800.0, 0.01);
    const auto x = play (volume, 0.2f, { { 0, 0.8f, 4800 }, { 2400, 0.2f, 1600 } }); // the first one is half way
    for (int t = 2432; t < 6400; t += 160) CHECK_NEAR (gainAt (x, full, (size_t) t), std::max (0.2, 0.5 - 0.3 * (t - 2400) / 1600.0), 0.01);
    const auto fast = play (volume, 0.1f, { { 0, 0.9f, 480 }, { 16, 0.91f, 16 } }); // what is left of it is not done in no time
    CHECK_NEAR (gainAt (fast, full, 240), 0.515, 0.04);

    const auto line = play (cutoff, 0.7f, { { 0, 0.2f, 0 }, { 0, 0.8f, 4800 } });
    for (const int t : { 2400, 3600, 6000 })
    {
        const float position = std::min (0.8f, 0.2f + 0.6f * (float) t / 4800.0f);
        const auto still = play (cutoff, position, {});
        CHECK_LT (largestDifference (line, still, (size_t) (t - 32), 64), 0.03 * peak (still));
    }
}

TEST_CASE ("engine: a line goes on while other values move, also when only the echoes are left")
{
    for (const bool isHeld : { true, false })
    {
        auto play = [isHeld] (int block, bool hasLine, float later) // of the main volume
        {
            Rig s;
            s[delayParam (DlyOn)] = 1.0f;
            s.on (57);
            s.play (0.2);
            if (! isHeld) s.off (57);
            s.play (0.2);
            if (hasLine) s.move (mixerParam (MixMain), 0.1f, 19200);
            s.play (0.2, block);
            if (later > 0.0f) s[mixerParam (MixMain)] = later;
            s.play (0.3, block);
            return s.l;
        };
        const auto line = play (9600, true, 0.0f);
        CHECK_GT (peak (line, 19200), 1.0e-3);
        CHECK (play (640, true, 0.0f) == line); // every block comes with all the values

        // A new value of its own ends it: a controller has the last word
        const auto x = play (640, true, 90.0f), without = play (640, false, 90.0f);
        CHECK_GT (largestDifference (x, without, 19200, 9600), 0.1 * peak (without, 19200, 9600));
        CHECK_LT (largestDifference (x, without, 35200, 9600), 1.0e-3 * peak (without, 35200, 9600)); // the line would still be on its way
    }
}

TEST_CASE ("engine: a note that starts while a line is under way gets what that says at the moment")
{
    auto play = [] (float start, float end)
    {
        Rig s;
        const int phase = oscParam (0, OscPhase);
        s[oscParam (0, OscRetrig)] = 1.0f;
        s[phase] = normalisedToValue (paramInfo (phase), start);
        s.play (0.1);
        s.move (phase, end, 9600);
        const auto from = s.play (0.1) + 4800;
        s.on (57);
        s.play (0.1);
        return std::vector<float> (s.l.begin() + (long) from, s.l.end());
    };
    const auto x = play (0.2f, 0.8f), still = play (0.5f, 0.5f);
    CHECK_LT (largestDifference (x, still, 0, 4800), 0.01 * peak (still));
}

TEST_CASE ("engine: a reset ends a line")
{
    auto play = [] (float start)
    {
        Rig s;
        const int volume = oscParam (0, OscVolume);
        s[volume] = normalisedToValue (paramInfo (volume), start);
        s.on (57);
        s.play (0.1);
        s.move (volume, 0.8f, 4800);
        s.play (0.01);
        s.e->reset();
        s.on (57);
        const auto from = s.play (0.1);
        s.move (volume, 0.2f, 4800);
        s.play (0.1);
        return std::vector<float> (s.l.begin() + (long) from, s.l.end());
    };
    CHECK_LT (largestDifference (play (0.2f), play (0.8f), 0, 9600), 1.0e-6);
}

TEST_CASE ("engine: while the amp envelopes are linked, a move of the one of part A is a move of both")
{
    auto play = [] (bool isLinked, int part, int samples)
    {
        Rig s;
        s[oscParam (0, OscVoices)] = 0.0f;
        s[oscParam (2, OscVoices)] = 1.0f; // only part B sounds
        s[oscParam (2, OscRetrig)] = 1.0f;
        for (int p : { 0, 1 }) s[ampEnvParam (p, AmpSustain)] = 100.0f;
        s[kAmpLinkParam] = isLinked ? 1.0f : 0.0f;
        s.on (57);
        s.play (0.1);
        s.move (ampEnvParam (part, AmpSustain), 0.0f, samples);
        s.play (0.2);
        return s.l;
    };
    for (const int samples : { 0, 4800 }) // a jump and a line
    {
        const auto moved = play (false, 1, samples), still = play (false, 0, samples);
        CHECK (moved != still);
        CHECK (play (true, 0, samples) == moved);
        CHECK (play (true, 1, samples) == still); // its own setting does not count
    }
}

TEST_CASE ("engine: lists and switches change at once, also when they are to move in a line")
{
    for (const auto& [param, position] : { std::pair { oscParam (0, OscWave), 1.0f }, { oscParam (0, OscNote), 0.0f }, { globalParam (GloSolo), 1.0f }, { kAmpLinkParam, 1.0f }, { delayParam (DlyOn), 1.0f } })
    {
        Rig a, b;
        for (auto* s : { &a, &b })
        {
            s->on (57);
            s->play (0.1);
            s->move (param, position, s == &a ? 0 : 4800);
            s->play (0.1);
        }
        CHECK (a.l == b.l);
        Rig c;
        c.on (57);
        c.play (0.2);
        if (param != kAmpLinkParam) CHECK (a.l != c.l);
    }
}

TEST_CASE ("engine: controllers with 128 steps are rounded off")
{
    for (const auto dest : { ModDest::MixA, ModDest::PanA, ModDest::CutoffA })
    {
        Rig s;
        s[oscParam (0, OscWave)] = (float) Wave::Sine;
        s[filterParam (0, FltType)] = (float) FilterType::LowPass;
        s[filterParam (0, FltCutoff)] = 500.0f;
        s[mixerParam (MixPartA)] = 20.0f;
        s[miscParam (0, MiscSource)] = (float) ModSource::ModWheel;
        s[miscParam (0, MiscDest1)] = (float) dest;
        s[miscParam (0, MiscAmount1)] = dest == ModDest::CutoffA ? 30.0f : 60.0f;
        s.on (83);
        s.play (0.1);
        const size_t start = s.l.size();
        for (int k = 1; k <= 60; ++k)
        {
            s.e->modWheel ((float) (20 + k) / 127.0f);
            s.play (0.0083, 64);
        }
        const double noise = besideTone (s.l, start + 1024, s.rate, 987.8, 300.0);
        INFO ("to destination %d: %.1f dB beside the tone", (int) dest, noise);
        CHECK_LT (noise, -72.0);
    }
}

TEST_CASE ("engine: a part that was silent for a while comes back in phase")
{
    Rig s;
    for (int o : { 0, 2 })
    {
        s[oscParam (o, OscWave)] = (float) Wave::Sine;
        s[oscParam (o, OscVoices)] = 1.0f;
        s[oscParam (o, OscRetrig)] = 1.0f;
    }
    s[mixerParam (MixPartA)] = s[mixerParam (MixPartB)] = 50.0f;
    s.on (57);
    s.play (0.1);
    const double together = s.level (s.play (0.1));
    for (const auto& [param, away, back] : std::initializer_list<std::array<float, 3>> { { (float) mixerParam (MixPartB), 0.0f, 50.0f }, { (float) globalParam (GloSolo), (float) Solo::PartA, 0.0f } })
        for (const double seconds : { 0.0371, 0.0813, 0.1237 })
        {
            s[(int) param] = away;
            s.play (seconds);
            s[(int) param] = back;
            s.play (0.05);
            CHECK_NEAR (s.level (s.play (0.1)), together, 0.5);
        }
}

TEST_CASE ("engine: a Free LFO always has the same random sequence, whatever was played before")
{
    auto sequence = [] (std::initializer_list<LfoTrigger> before)
    {
        Rig s;
        s[lfoParam (0, LfoWaveform)] = (float) LfoWave::SampleHold;
        s[lfoParam (0, LfoSync)] = 1.0f;
        for (const auto trigger : before)
        {
            s[lfoParam (0, LfoTrig)] = (float) trigger;
            for (int n : { 60, 64, 67 })
            {
                s.on (n);
                s.play (0.1);
                s.off (n);
            }
        }
        s[lfoParam (0, LfoTrig)] = (float) LfoTrigger::Free;
        s.on (60);
        std::vector<float> values;
        for (int beat = 0; beat < 12; ++beat)
        {
            Transport t;
            t.playing = true;
            t.ppq = beat + 0.01;
            s.e->setTransport (t);
            s.play (0.01);
            values.push_back (s.e->telemetry().lfo[0].load());
        }
        return values;
    };
    const auto fresh = sequence ({});
    CHECK (sequence ({ LfoTrigger::Mono }) == fresh);
    CHECK (sequence ({ LfoTrigger::Mono, LfoTrigger::Poly }) == fresh);
}

TEST_CASE ("engine: a control moves as fast in small blocks as in large ones")
{
    auto render = [] (int block)
    {
        Rig s;
        s.on (45);
        s.play (0.3);
        s[oscParam (0, OscVolume)] = 0.0f;
        s.play (0.05, block);
        return std::vector<float> (s.l.begin() + 14400, s.l.end());
    };
    const auto reference = render (256);
    for (int block : { 1, 5, 100 })
    {
        auto x = render (block);
        for (size_t i = 0; i < x.size(); ++i) x[i] -= reference[i];
        const double difference = toDb (rms (x) / rms (reference));
        INFO ("blocks of %d: %.1f dB", block, difference);
        CHECK_LT (difference, -40.0);
    }
}

TEST_CASE ("engine: nothing makes it go wild")
{
    Rng rng;
    double loudest = 0.0;
    bool finite = true;
    for (int round = 0; round < 60; ++round)
    {
        const double rates[] { 8000.0, 44100.0, 48000.0, 96000.0, 192000.0 };
        Rig s (rates[round % 5]);
        s.v[0] = 0.0f;
        for (int block = 0; block < 60; ++block)
        {
            if (block % 20 == 0)
                for (int i = 0; i < kNumParams; ++i)
                {
                    const auto& info = paramInfo (i);
                    const auto what = rng.nextU32() % 12;
                    s[i] = what == 0 ? info.min : what == 1 ? info.max : normalisedToValue (info, rng.next01());
                    if (round % 10 == 9 && what == 2) s[i] = std::numeric_limits<float>::quiet_NaN();
                    if (round % 10 == 9 && what == 3) s[i] = std::numeric_limits<float>::infinity();
                }
            s[mixerParam (MixMain)] = 100.0f;
            for (uint32_t k = rng.nextU32() % 4; k > 0; --k)
            {
                const int note = (int) (rng.nextU32() % 128);
                switch (rng.nextU32() % 8)
                {
                    case 0:  s.off (note); break;
                    case 1:  s.e->pitchBend (rng.nextBipolar()); break;
                    case 2:  s.e->modWheel (rng.next01()); break;
                    case 3:  s.e->sustainPedal (note % 2 == 0); break;
                    case 4:  s.e->aftertouch (rng.next01()); break;
                    default: s.on (note, rng.next01()); break;
                }
            }
            Transport t;
            t.playing = rng.next01() < 0.5f;
            t.bpm = 20.0 + 400.0 * rng.next01();
            t.ppq = 1000.0 * rng.nextBipolar();
            s.e->setTransport (t);
            s.play ((1.0 + rng.nextU32() % 700) / s.rate);
        }
        finite = finite && allFinite (s.l) && allFinite (s.r);
        loudest = std::max (loudest, std::max (peak (s.l), peak (s.r)));
    }
    INFO ("random everything: up to %.1f dBFS", toDb (loudest));
    CHECK (finite);
    CHECK_LT (toDb (loudest), 45.0);
}
