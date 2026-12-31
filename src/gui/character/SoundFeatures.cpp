// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "SoundFeatures.h"
#include "Shapes.h"

#include <juce_dsp/juce_dsp.h>

namespace miguelo
{
namespace
{
using shapes::saturate;
using shapes::smooth;

float share (const float* values, int index)   { return saturate (0.01f * values[index]); }
bool isOn (const float* values, int index)     { return values[index] > 0.5f; }

/** Loudness of what remains when two things leave each other room. */
float together (float a, float b)              { return 1.0f - (1.0f - a) * (1.0f - b); }

/** The three curves hardly touch a sound until the amount is well up. A low rate or resolution is heard sooner. */
float dirtOf (DistType type, float amount)
{
    if (type == DistType::Decimate || type == DistType::BitCrush) return std::sqrt (amount);
    const float drive = 0.25f + 50.0f * amount * amount * amount; // the engine's
    return drive / (drive + 2.5f);
}

float distortionOf (const float* values)
{
    const float effect = isOn (values, distParam (DistOn)) ? dirtOf ((DistType) (int) values[distParam (DistTypeSel)], share (values, distParam (DistAmount)))
                                                                 * share (values, distParam (DistMix)) : 0.0f;
    const float filters = std::max (share (values, filterParam (0, FltDrive)), share (values, filterParam (1, FltDrive)));
    return together (effect, 0.35f * filters);
}

float spaceOf (const float* values)
{
    const float reverb = isOn (values, reverbParam (RevOn)) ? share (values, reverbParam (RevMix)) * (0.9f + 0.9f * share (values, reverbParam (RevSize))) : 0.0f;
    const float delay = isOn (values, delayParam (DlyOn)) ? share (values, delayParam (DlyMix)) * (0.5f + 0.8f * share (values, delayParam (DlyFeedback))) : 0.0f;
    return together (saturate (reverb), saturate (delay));
}
} // namespace

//==============================================================================
struct SoundAnalyser::Memory
{
    static constexpr int kOrder = 11, kFrame = 1 << kOrder; // 43 ms
    static constexpr int kLength = 4 * kFrame;

    /** Takes in what the engine has played since the last time, at 44 to 48 kHz. Returns the highest peak. */
    float listen (const Telemetry& t, double sampleRate, float dt)
    {
        const double nominal = sampleRate > 8000.0 ? sampleRate : 48000.0;
        const int factor = std::max (1, juce::roundToInt (nominal / 48000.0));
        rate = (float) (nominal / factor);

        const uint32_t written = t.ringWrite.load (std::memory_order_acquire);
        const uint32_t fresh = isFirstTime ? 0 : std::min<uint32_t> (written - read, Telemetry::kRingSize - 1024);
        isFirstTime = false;
        read = written;
        hungryFor = fresh > 0 ? 0.0f : hungryFor + dt;
        if (hungryFor > 0.1f) // the host has stopped calling the engine
            for (int i = 0; i < juce::roundToInt (dt * rate); ++i) store (0.0f);

        float peak = 0.0f;
        for (uint32_t i = written - fresh; i != written; ++i)
        {
            const float l = finite (t.ringL[i & (Telemetry::kRingSize - 1)]), r = finite (t.ringR[i & (Telemetry::kRingSize - 1)]);
            peak = std::max ({ peak, std::fabs (l), std::fabs (r) });
            sum += 0.5f * (l + r);
            if (++summed < factor) continue;
            store (sum / (float) factor);
            sum = 0.0f;
            summed = 0;
        }
        return peak;
    }

    float rms() const
    {
        double power = 0.0;
        for (int i = 0; i < kFrame; ++i) power += (double) at (kFrame - i) * at (kFrame - i);
        return (float) std::sqrt (power / kFrame);
    }

    /** Where in the spectrum the sound sits. */
    void measureColour (SoundFeatures& f)
    {
        for (int i = 0; i < kFrame; ++i) spectrum[(size_t) i] = at (kFrame - i);
        std::fill (spectrum.begin() + kFrame, spectrum.end(), 0.0f);
        hann.multiplyWithWindowingTable (spectrum.data(), (size_t) kFrame);
        fft.performFrequencyOnlyForwardTransform (spectrum.data(), true);

        float low = 0.0f, high = 0.0f, total = 1.0e-9f, magnitudes = 1.0e-6f, moment = 0.0f;
        const float binWidth = rate / (float) kFrame;
        for (int bin = 1; bin < kFrame / 2; ++bin)
        {
            const float hz = binWidth * (float) bin, magnitude = spectrum[(size_t) bin], power = magnitude * magnitude;
            if (hz > 16000.0f) break;
            low += power * (1.0f - smooth (90.0f, 180.0f, hz));
            high += power * smooth (1800.0f, 3600.0f, hz);
            total += power;
            magnitudes += magnitude;
            moment += magnitude * hz;
        }
        f.bass = low / total;
        f.treble = high / total;
        f.mids = std::max (0.0f, 1.0f - f.bass - f.treble);
        f.brightness = saturate (std::log2 (std::max (1.0f, moment / magnitudes) / 150.0f) / std::log2 (6000.0f / 150.0f));
    }

    /** About three periods of the newest note. Of all the places to start from, takes the one that looks
        most like the previous picture, so that it stands still, and prefers rising edges. */
    void drawWaveform (SoundFeatures& f, float dt)
    {
        const float hz = 440.0f * std::exp2 ((float) (f.lastNote - 69) / 12.0f);
        const float period = std::clamp (rate / hz, 8.0f, 0.025f * rate);
        const float wanted = std::clamp (3.2f * period, 0.006f * rate, 0.042f * rate);
        window = window > 0.0f ? wanted + (window - wanted) * std::exp (-12.0f * dt) : wanted;

        const int edge = std::max (2, (int) (0.25f * period));
        const int last = (int) window + 3, first = last + (int) (2.0f * period);
        float before = 0.0f, after = 0.0f, best = -1.0e9f;
        for (int i = 0; i < edge; ++i)
        {
            before += at (first + edge - i);
            after += at (first - i);
        }
        int start = first;
        for (int i = first; i > last; --i)
        {
            const float score = likeness (i) + 0.05f * (after - before) / (float) edge;
            if (score > best)
            {
                best = score;
                start = i;
            }
            before += at (i) - at (i + edge);
            after += at (i - edge) - at (i);
        }

        float power = 1.0e-9f;
        for (size_t i = 0; i < f.scope.size(); ++i)
        {
            const float position = spacing() * (float) i;
            const int whole = (int) position;
            f.scope[i] = shapes::mix (at (start - whole), at (start - whole - 1), position - (float) whole);
            power += f.scope[i] * f.scope[i];
        }
        const float normal = std::sqrt ((float) f.scope.size() / power);
        for (size_t i = 0; i < f.scope.size(); ++i) previous[i] = normal * f.scope[i];
    }

    /** Notes since the last call, given how many there have been in total. */
    int countNotes (uint32_t total, float dt)
    {
        const uint32_t fresh = isFirstTime ? 0 : total - noteOns;
        noteOns = total;
        const bool isNew = fresh > 0;
        sinceStroke += dt;
        if (isNew && sinceStroke > 0.03f)
        {
            interval = sinceStroke > kPause ? kPause : interval * std::pow (sinceStroke / interval, 0.35f);
            sinceStroke = 0.0f;
        }
        return (int) std::min<uint32_t> (fresh, 128);
    }
    /** A chord counts as one stroke. */
    float strokesPerSecond() const { return 1.0f / std::max ({ 0.02f, interval, 0.8f * sinceStroke }); }

    float silentFor = 0.0f, clipping = 0.0f;

private:
    static constexpr float kPause = 1.5f; // seconds that part two phrases

    static float finite (const std::atomic<float>& x)
    {
        const float value = x.load (std::memory_order_relaxed);
        return std::isfinite (value) ? std::clamp (value, -16.0f, 16.0f) : 0.0f;
    }
    void store (float x)
    {
        history[newest & (kLength - 1)] = x;
        ++newest;
    }
    /** The sample that was stored so many samples ago; the newest is at 1. */
    float at (int ago) const { return history[(newest - (uint32_t) ago) & (kLength - 1)]; }

    /** Samples between two points of the scope. */
    float spacing() const { return window / (float) (SoundFeatures::kScopeSize - 1); }
    float likeness (int start) const
    {
        constexpr int stride = 8;
        float total = 0.0f;
        for (int i = 0; i < SoundFeatures::kScopeSize; i += stride) total += previous[(size_t) i] * at (start - (int) (spacing() * (float) i));
        return total * (float) stride / (float) SoundFeatures::kScopeSize;
    }

    std::array<float, kLength> history {};
    uint32_t newest = 0, read = 0, noteOns = 0;
    bool isFirstTime = true;
    float rate = 48000.0f, hungryFor = 0.0f;
    float sum = 0.0f;
    int summed = 0;

    juce::dsp::FFT fft { kOrder };
    juce::dsp::WindowingFunction<float> hann { (size_t) kFrame, juce::dsp::WindowingFunction<float>::hann, false };
    std::array<float, 2 * kFrame> spectrum {};

    float window = 0.0f;
    std::array<float, SoundFeatures::kScopeSize> previous {}; // picture, at unit loudness
    float interval = kPause, sinceStroke = 10.0f;
};

//==============================================================================
SoundAnalyser::SoundAnalyser() : memory (std::make_unique<Memory>()) {}
SoundAnalyser::~SoundAnalyser() = default;

SoundFeatures SoundAnalyser::analyse (Telemetry& t, const float* values, double sampleRate, float frameTime)
{
    auto& m = *memory;
    const float dt = std::isfinite (frameTime) ? std::clamp (frameTime, 0.0f, 1.0f) : 0.0f;
    constexpr auto relaxed = std::memory_order_relaxed;

    SoundFeatures f;
    f.activeNotes = t.activeNotes.load (relaxed);
    f.heldNotes = t.heldNotes.load (relaxed);
    f.lastNote = std::clamp (t.lastNote.load (relaxed), 0, 127);
    f.lastVelocity = t.lastVelocity.load (relaxed);
    f.pitchBend = t.pitchBend.load (relaxed);
    f.modWheel = t.modWheel.load (relaxed);
    f.bpm = t.bpm.load (relaxed);
    f.voiceLoad = saturate ((float) f.activeNotes / std::max (1.0f, values[globalParam (GloPolyphony)]));
    f.distortion = distortionOf (values);
    f.space = spaceOf (values);

    f.newNotes = m.countNotes (t.noteOnCount.load (relaxed), dt);
    f.notesPerSecond = m.strokesPerSecond();

    const float peak = m.listen (t, sampleRate, dt), loudness = juce::Decibels::gainToDecibels (m.rms());
    f.level = saturate ((loudness + 42.0f) / 40.0f); // one note of a typical patch is in the middle
    m.clipping = std::max (saturate ((peak - 1.0f) / 0.5f), m.clipping * std::exp (-3.0f * dt));
    f.clipping = m.clipping;
    m.silentFor = loudness > -60.0f || f.newNotes > 0 ? 0.0f : m.silentFor + dt;
    f.silentFor = m.silentFor;
    if (loudness > -80.0f)
    {
        m.measureColour (f);
        m.drawWaveform (f, dt);
    }
    return f;
}

} // namespace miguelo
