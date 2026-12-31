// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "FxPanel.h"

#include <complex>

namespace miguelo
{
namespace
{
struct PageInfo { const char* tab; int onParam; int firstParam; int numParams; };

const PageInfo& pageInfo (int page)
{
    static const PageInfo info[]
    {
        { "Arp",        arpParam (ArpOn),       kArpBase,    kArpStride + kNumArpSteps * kStepStride },
        { "Distort",    distParam (DistOn),     kDistBase,   kDistStride },
        { "Phaser",     phaserParam (PhsOn),    kPhaserBase, kPhsStride },
        { "Chorus",     chorusParam (ChoOn),    kChorusBase, kChoStride },
        { "EQ",         eqParam (EqOn),         kEqBase,     kEqStride },
        { "Reverb",     reverbParam (RevOn),    kReverbBase, kRevStride },
        { "Delay",      delayParam (DlyOn),     kDelayBase,  kDlyStride },
        { "Compressor", compParam (CmpOn),      kCompBase,   kCmpStride },
    };
    return info[page];
}

/** Draws a picture of what the effect does with its current settings. */
class FxGraph : public juce::Component
{
public:
    using Painter = std::function<void (juce::Graphics&, juce::Rectangle<float>, const std::function<float (int)>&)>;

    FxGraph (GuiContext& c, std::initializer_list<int> params, Painter p)
        : context (c), painter (std::move (p)), watcher (c.processor, params, [this] { repaint(); })
    {
        setInterceptsMouseClicks (false, false);
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour (colours::ink);
        g.fillRoundedRectangle (area, 8.0f);
        painter (g, area.reduced (8.0f), [this] (int p) { return context.processor.getValue (p); });
    }

private:
    GuiContext& context;
    Painter painter;
    ParamWatcher watcher;
};

/** Plots y (x) for x and y in 0..1. */
void plotCurve (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (float)>& y, juce::Colour colour)
{
    juce::Path p;
    constexpr int steps = 120;
    for (int i = 0; i <= steps; ++i)
    {
        const float x = (float) i / (float) steps;
        const juce::Point<float> point (r.getX() + x * r.getWidth(), r.getBottom() - juce::jlimit (0.0f, 1.0f, y (x)) * r.getHeight());
        if (i == 0) p.startNewSubPath (point);
        else        p.lineTo (point);
    }
    g.setColour (colour.withAlpha (0.22f));
    g.strokePath (p, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void axis (juce::Graphics& g, juce::Rectangle<float> r, float y)
{
    g.setColour (colours::inkLight);
    g.fillRect (r.getX(), r.getBottom() - y * r.getHeight(), r.getWidth(), 1.0f);
}

float hzAt (float x) { return 20.0f * std::pow (1000.0f, x); }

//==============================================================================
void paintDistortion (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (int)>& v)
{
    axis (g, r, 0.5f);
    const auto type = (DistType) (int) v (distParam (DistTypeSel));
    const float amount = 0.01f * v (distParam (DistAmount)), mix = 0.01f * v (distParam (DistMix));
    // One period of a sine through the curves of the engine, scaled to fit
    constexpr float level = 0.5f, periodMs = 10.0f;
    const float k = 0.25f + 50.0f * amount * amount * amount;
    const float step = 64.0f / 3.0f * std::exp2 (10.0f * amount - 12.5f), hold = std::exp2 (12.0f * amount) / 88.2f / periodMs;
    auto shape = [=] (float x)
    {
        const float in = level * std::sin (juce::MathConstants<float>::twoPi * (type == DistType::Decimate ? std::floor (x / hold) * hold : x));
        const float drive = std::abs (k * in);
        float wet = in;
        switch (type)
        {
            case DistType::Overdrive: wet = std::copysign ((drive + drive * drive) / (1.0f + drive + drive * drive), in); break;
            case DistType::Foldback:  wet = std::copysign (drive / (1.0f + 0.25f * drive * drive), in); break;
            case DistType::Clip:      wet = std::copysign (juce::jmin (1.0f, drive), in); break;
            case DistType::BitCrush:  wet = step * std::round (in / step); break;
            case DistType::Decimate:
            case DistType::Count:     break;
        }
        return wet;
    };
    float peak = 1.0e-3f;
    for (int i = 0; i < 200; ++i) peak = juce::jmax (peak, std::abs (shape ((float) i / 200.0f)));
    plotCurve (g, r, [=] (float x)
    {
        const float dry = std::sin (juce::MathConstants<float>::twoPi * x);
        return 0.5f + 0.42f * (dry + mix * (shape (x) / peak - dry));
    }, colours::fx);
}

/** Share of the effect in the output of delay and reverb, 0..1. */
float wetGain (float mixPercent) { return 1.0f - std::cos (0.005f * kPi * mixPercent); }

void paintPhaser (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (int)>& v)
{
    PhaserSettings settings;
    settings.centerHz = v (phaserParam (PhsFreq));
    settings.spread = 0.01f * v (phaserParam (PhsSpread));
    settings.lrOffset = 0.01f * v (phaserParam (PhsOffset));
    settings.feedback = 0.01f * v (phaserParam (PhsFeedback));
    settings.mix = 0.01f * v (phaserParam (PhsMix));
    for (const bool right : { true, false })
        plotCurve (g, r, [&] (float x) { return 0.62f + 0.018f * gainToDb ((float) Phaser::gainAt (hzAt (x), settings, right)); }, right ? colours::tongue : colours::fx);
}

void paintChorus (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (int)>& v)
{
    const float delay = v (chorusParam (ChoDelay)), rate = v (chorusParam (ChoRate));
    const float swing = (float) Chorus::swingMs (delay, rate, 0.01f * v (chorusParam (ChoDepth)));
    const float cycles = 1.0f + 2.0f * juce::jlimit (0.0f, 1.0f, std::log10 (rate * 10.0f) * 0.5f);
    auto tap = [&] (float ms, float phase, juce::Colour colour)
    {
        plotCurve (g, r, [&] (float x) { return 0.06f + 0.09f * std::sqrt (ms + swing * std::sin (juce::MathConstants<float>::twoPi * (x * cycles + phase))); }, colour);
    };
    if (v (chorusParam (ChoDual)) >= 0.5f)
    {
        tap ((float) Chorus::kSecondTap * delay, 0.125f, colours::mod);
        tap ((float) Chorus::kSecondTap * delay, 0.375f, colours::fx);
    }
    tap (delay, 0.25f, colours::mod);
    tap (delay, 0.0f, colours::fx);
}

void paintEq (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (int)>& v)
{
    axis (g, r, 0.5f);
    const float bassDb = v (eqParam (EqBass)), trebleDb = v (eqParam (EqTreble));
    const float bassHz = v (eqParam (EqBassFreq)), trebleHz = Equalizer::trebleCorner (v (eqParam (EqTrebleFreq)));
    const bool twoPole = v (eqParam (EqModeSel)) >= 0.5f;

    // Decibels that two boosts add at a frequency. Cuts are the same, upside down.
    auto boost = [=] (float bass, float treble, float hz)
    {
        const float low = dbToGain (std::max (0.0f, bass)), high = dbToGain (std::max (0.0f, treble));
        if (twoPole)
        {
            auto shelf = [] (float gain, float w) { return gainToDb (std::sqrt ((gain * gain + std::pow (w, 4.0f)) / (1.0f + std::pow (w, 4.0f)))); };
            return shelf (low, hz / bassHz) + shelf (high, trebleHz / hz);
        }
        const std::complex<float> s (0.0f, hz);
        return gainToDb (std::abs (1.0f + (low - 1.0f) * bassHz / (bassHz + s) + (high - 1.0f) * s / (trebleHz + s)));
    };
    const float level = Equalizer::levelDb (bassDb, trebleDb);
    plotCurve (g, r, [=] (float x)
    {
        const float hz = hzAt (x);
        return 0.5f + (level + boost (bassDb, trebleDb, hz) - boost (-bassDb, -trebleDb, hz)) / 40.0f;
    }, colours::fx);
}

void paintDelay (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (int)>& v)
{
    axis (g, r, 0.5f);
    const bool sync = v (delayParam (DlySync)) >= 0.5f, pingPong = v (delayParam (DlyPingPong)) >= 0.5f;
    auto beats = [&] (int division, int ms) { return sync ? (float) kTempoDivisions[delayDivision ((int) v (division))].quarterNotes : v (ms) / 500.0f; };
    const float times[] { beats (delayParam (DlyDivL), delayParam (DlyMsL)), beats (delayParam (DlyDivR), delayParam (DlyMsR)) };
    const float feedback = 0.01f * v (delayParam (DlyFeedback)), width = 0.01f * v (delayParam (DlyWidth)), wet = wetGain (v (delayParam (DlyMix)));
    const float window = juce::jmax (2.0f, 4.0f * juce::jmax (times[0], times[1])); // quarter notes shown

    auto bar = [&] (float beat, float gain, int side, juce::Colour c)
    {
        gain = juce::jmin (1.0f, gain);
        const float x = r.getX() + 2.0f + beat / window * (r.getWidth() - 4.0f), h = r.getHeight() * 0.46f * gain;
        g.setColour (c.withAlpha (0.35f + 0.65f * gain));
        const float cy = r.getCentreY();
        if (side <= 0) g.fillRoundedRectangle (x - 2.0f, cy - h, 4.0f, h, 1.5f);
        if (side >= 0) g.fillRoundedRectangle (x - 2.0f, cy, 4.0f, h, 1.5f);
    };
    bar (0.0f, 1.0f - wet, 0, colours::cream);
    if (pingPong)
    {
        // What enters on each side bounces to the other one and back
        const float spread = 0.01f * v (delayParam (DlySpread)), entry[] { 0.5f + spread, 0.5f - 0.5f * spread };
        for (int first = 0; first < 2; ++first)
        {
            float gain = wet * entry[first], t = times[first];
            for (int side = first; t < window && gain > 0.03f; gain *= feedback, side = 1 - side, t += times[side])
                bar (t, gain, width < 0.1f ? 0 : (side == 0 ? -1 : 1), side == 0 ? colours::fx : colours::mod);
        }
        return;
    }
    for (int side = 0; side < 2; ++side)
        for (float t = times[side], gain = wet; t < window && gain > 0.03f; t += times[side], gain *= feedback)
            bar (t, gain, side == 0 ? -1 : 1, side == 0 ? colours::fx : colours::mod);
}

void paintReverb (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (int)>& v)
{
    const float damp = 0.01f * v (reverbParam (RevDamp)), wet = wetGain (v (reverbParam (RevMix)));
    const float decay = juce::jmax (0.1f, Reverb::decaySeconds (0.01f * v (reverbParam (RevSize)))), start = 0.016f + 0.001f * v (reverbParam (RevPredelay));
    Rng rng;
    g.setColour (colours::cream.withAlpha (1.0f - 0.8f * wet));
    g.fillRoundedRectangle (r.getX(), r.getBottom() - r.getHeight() * (1.0f - wet), 4.0f, r.getHeight() * (1.0f - wet), 1.5f);
    constexpr int bars = 56;
    constexpr float seconds = 2.0f;
    for (int i = 1; i < bars; ++i)
    {
        const float x = (float) i / (float) bars, t = seconds * x - start;
        if (t < 0.0f) continue;
        // The square root of the level shows more of the tail
        const float gain = std::sqrt (wet) * std::pow (10.0f, -1.5f * t / decay) * (0.55f + 0.45f * rng.next01());
        g.setColour (colours::fx.interpolatedWith (colours::partB, damp * x).withAlpha (0.35f + 0.65f * gain));
        g.fillRoundedRectangle (r.getX() + x * r.getWidth(), r.getBottom() - gain * r.getHeight() * 0.92f, 2.2f, gain * r.getHeight() * 0.92f, 1.0f);
    }
}

void paintCompressor (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (int)>& v)
{
    CompressorSettings settings;
    settings.thresholdDb = v (compParam (CmpThreshold));
    settings.ratio = v (compParam (CmpRatio));
    settings.gainDb = v (compParam (CmpGain));
    const auto curve = Compressor::curveFor (settings);
    g.setColour (colours::inkLight);
    g.drawLine ({ r.getBottomLeft(), r.getTopRight() }, 1.0f);
    plotCurve (g, r, [=] (float x)
    {
        const float in = -48.0f + 54.0f * x; // relative to a threshold of 0 dB
        return (in + curve.gain - curve.reduction (in + Compressor::kReferenceDb) + 48.0f) / 54.0f;
    }, colours::fx);
}

//==============================================================================
/** Velocity bar of one arpeggiator step; 0 is a rest and shows a dash. */
class StepBar : public ParamControl
{
public:
    StepBar (GuiContext& c, int paramIndex, juce::Colour a) : ParamControl (c, paramIndex, a) { pixelsForFullRange = 70.0f; }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const bool hot = isMouseOver() || isBeingEdited();
        g.setColour (colours::ink);
        g.fillRoundedRectangle (area, 5.0f);
        const float h = (area.getHeight() - 4.0f) * getPosition();
        if (h > 0.5f)
        {
            const auto bar = area.reduced (2.0f).removeFromBottom (h);
            g.setGradientFill ({ hot ? accent.brighter (0.3f) : accent, 0.0f, bar.getY(), accent.withMultipliedAlpha (0.45f), 0.0f, area.getBottom(), false });
            g.fillRoundedRectangle (bar, 4.0f);
        }
        const bool rest = getValue() < 0.5f;
        drawLabel (g, rest ? "-" : juce::String ((int) getValue()), area.reduced (1.0f, 2.0f).removeFromBottom (13.0f), FontWeight::SemiBold, 11.0f,
                   rest ? colours::creamDim : colours::cream);
    }
};
} // namespace

//==============================================================================
class FxPanel::StepGrid : public Panel
{
public:
    explicit StepGrid (GuiContext& c) : Panel (c, {}, colours::fx), watcher (c.processor, { arpParam (ArpWrap) }, [this] { repaint(); })
    {
        for (int s = 0; s < kNumArpSteps; ++s)
        {
            const int x = kLeft + s * kColumn + 2;
            add<StepBar> ({ x, 9, kColumn - 4, 47 }, arpStepParam (s, StepVelocity), accent);
            add<ValueBox> ({ x, 59, kColumn - 4, 17 }, arpStepParam (s, StepTranspose), accent).setCaption ({});
            add<Switch> ({ x, 79, kColumn - 4, 14 }, arpStepParam (s, StepHold), colours::banana, true).setCaption ({});
        }
    }

    void setCurrentStep (int s)
    {
        if (std::exchange (step, s) != s) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const char* rows[] { "Velocity", "Transp.", "Hold" };
        const float ys[] { 24.0f, 59.0f, 78.0f };
        for (int i = 0; i < 3; ++i)
            drawLabel (g, rows[i], { 0.0f, ys[i], (float) kLeft - 6.0f, 16.0f }, FontWeight::Medium, 11.0f, colours::creamDim, juce::Justification::centredRight);

        const int wrap = numPlayed();
        for (int s = 0; s < kNumArpSteps; ++s)
        {
            const float x = (float) (kLeft + s * kColumn);
            const auto colour = s == step ? colours::tongue : (s < wrap ? (s % 4 == 0 ? colours::cream : colours::inkLine) : colours::inkLight);
            g.setColour (colour);
            g.fillRoundedRectangle (x + 3.0f, 2.0f, (float) kColumn - 6.0f, 4.0f, 2.0f);
        }
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        const int wrap = numPlayed();
        g.setColour (colours::inkDark.withAlpha (0.65f));
        g.fillRect (kLeft + wrap * kColumn, 8, (kNumArpSteps - wrap) * kColumn, getHeight() - 8);
    }

private:
    /** Steps beyond the wrap point never play; 0 means that there is none. */
    int numPlayed() const
    {
        const int wrap = (int) context.processor.getValue (arpParam (ArpWrap));
        return wrap == 0 ? kNumArpSteps : wrap;
    }

    static constexpr int kLeft = 52, kColumn = 36;
    int step = -1;
    ParamWatcher watcher;
};

//==============================================================================
class FxPanel::Tab : public juce::Component, public juce::SettableTooltipClient
{
public:
    Tab (GuiContext& c, int pageIndex, std::function<void()> onSelect)
        : lamp (c, pageInfo (pageIndex).onParam, colours::fx), select (std::move (onSelect)), name (pageInfo (pageIndex).tab)
    {
        lamp.setCaption ({});
        lamp.setBounds (5, 1, 17, 18);
        addAndMakeVisible (lamp);
        setTitle (name);
    }

    void setSelected (bool s) { if (std::exchange (selected, s) != s) repaint(); }
    void setModulated (bool m) { if (std::exchange (modulated, m) != m) repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().withTrimmedBottom (1.0f);
        if (selected)
        {
            g.setColour (colours::inkDark);
            g.fillRoundedRectangle (r.withTrimmedRight (-10.0f), 7.0f);
        }
        drawLabel (g, name, r.withTrimmedLeft (25.0f), FontWeight::SemiBold, 13.0f, selected ? colours::fx : (isMouseOver (true) ? colours::cream : colours::creamDim), juce::Justification::centredLeft);
        if (modulated)
        {
            g.setColour (colours::mod);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ r.getRight() - 9.0f, r.getCentreY() }));
        }
    }

    void mouseDown (const juce::MouseEvent&) override { select(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button,
                                                             juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this] { select(); }));
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    Switch lamp;
    std::function<void()> select;
    const juce::String name;
    bool selected = false, modulated = false;
};

//==============================================================================
namespace
{
/** One effect: picture on the left, controls on the right. Coordinates inside the page (648 x 172). */
class FxPage : public Panel
{
public:
    FxPage (GuiContext& c, int page) : Panel (c, {}, colours::fx)
    {
        const auto& info = pageInfo (page);
        addCopyPaste (info.tab, info.firstParam, info.numParams, { 640, 8 });
        switch (page)
        {
            case FxPanel::Distort: buildDistortion(); break;
            case FxPanel::Phase:   buildPhaser(); break;
            case FxPanel::Choir:   buildChorus(); break;
            case FxPanel::Tone:    buildEq(); break;
            case FxPanel::Room:    buildReverb(); break;
            case FxPanel::Echo:    buildDelay(); break;
            case FxPanel::Squash:  buildCompressor(); break;
            default: break;
        }
    }

    void paint (juce::Graphics&) override {}

private:
    void graph (std::initializer_list<int> params, FxGraph::Painter p, int width = 210)
    {
        own (std::make_unique<FxGraph> (context, params, std::move (p)), { 12, 14, width, 144 });
    }
    void knob (int x, int y, int param, int size = 64) { add<Knob> ({ x, y, size, size + Knob::kCaptionHeight }, param, accent); }

    /** A time is a note length while in sync with the song, else a knob. */
    void showWhenSynced (int syncParam, const std::vector<juce::Component*>& synced, const std::vector<juce::Component*>& freeRunning)
    {
        auto update = [this, syncParam, synced, freeRunning]
        {
            const bool on = context.processor.getValue (syncParam) >= 0.5f;
            for (auto* c : synced) c->setVisible (on);
            for (auto* c : freeRunning) c->setVisible (! on);
        };
        update();
        watcher = std::make_unique<ParamWatcher> (context.processor, std::initializer_list<int> { syncParam }, update);
    }

    void buildDistortion()
    {
        graph ({ distParam (DistTypeSel), distParam (DistAmount), distParam (DistMix) }, paintDistortion);
        add<Segments> ({ 240, 16, 350, 26 }, distParam (DistTypeSel), juce::StringArray { "Overdrive", "Foldback", "Clip", "Decimate", "Bitcrush" }, accent);
        knob (280, 58, distParam (DistAmount), 84);
        knob (430, 66, distParam (DistMix), 72);
    }
    void buildPhaser()
    {
        graph ({ phaserParam (PhsFreq), phaserParam (PhsSpread), phaserParam (PhsOffset), phaserParam (PhsMix), phaserParam (PhsFeedback) }, paintPhaser, 190);
        knob (244, 10, phaserParam (PhsFreq), 60);
        const int top[] { PhsSpread, PhsOffset, PhsWidth }, bottom[] { PhsGain, PhsFeedback, PhsMix };
        for (int i = 0; i < 3; ++i)
        {
            knob (344 + i * 90, 10, phaserParam (top[i]), 60);
            knob (344 + i * 90, 90, phaserParam (bottom[i]), 60);
        }
        auto& division = add<ValueBox> ({ 214, 104, 62, 36 }, phaserParam (PhsDivision), accent);
        auto& rate = add<Knob> ({ 215, 90, 60, 75 }, phaserParam (PhsRate), accent);
        showWhenSynced (phaserParam (PhsSync), { &division }, { &rate });
        add<Switch> ({ 284, 113, 56, 18 }, phaserParam (PhsSync), accent);
    }
    void buildChorus()
    {
        graph ({ chorusParam (ChoDelay), chorusParam (ChoDepth), chorusParam (ChoRate), chorusParam (ChoDual) }, paintChorus);
        const int top[] { ChoDelay, ChoRate, ChoDepth }, bottom[] { ChoFeedback, ChoWidth, ChoMix };
        for (int i = 0; i < 3; ++i)
        {
            knob (250 + i * 92, 10, chorusParam (top[i]), 60);
            knob (250 + i * 92, 90, chorusParam (bottom[i]), 60);
        }
        add<Switch> ({ 536, 96, 84, 28 }, chorusParam (ChoDual), accent, true).setTooltip ("Four delay lines instead of two");
    }
    void buildEq()
    {
        graph ({ eqParam (EqModeSel), eqParam (EqBass), eqParam (EqBassFreq), eqParam (EqTreble), eqParam (EqTrebleFreq) }, paintEq, 260);
        add<Segments> ({ 298, 16, 130, 22 }, eqParam (EqModeSel), juce::StringArray { "1 Pole", "2 Pole" }, accent).setTooltip ("How steeply bass and treble are told apart: 6 or 12 dB per octave");
        knob (298, 54, eqParam (EqBass), 74);
        knob (380, 66, eqParam (EqBassFreq), 60);
        knob (462, 54, eqParam (EqTreble), 74);
        knob (544, 66, eqParam (EqTrebleFreq), 60);
    }
    void buildReverb()
    {
        graph ({ reverbParam (RevSize), reverbParam (RevDamp), reverbParam (RevPredelay), reverbParam (RevMix) }, paintReverb);
        const int params[] { RevPredelay, RevSize, RevDamp, RevWidth, RevMix };
        for (int i = 0; i < 5; ++i) knob (238 + i * 78, 50, reverbParam (params[i]), i == 1 || i == 4 ? 70 : 62);
    }
    void buildDelay()
    {
        graph ({ delayParam (DlySync), delayParam (DlyPingPong), delayParam (DlyDivL), delayParam (DlyDivR), delayParam (DlyMsL), delayParam (DlyMsR),
                 delayParam (DlyFeedback), delayParam (DlySpread), delayParam (DlyWidth), delayParam (DlyMix) }, paintDelay, 180);

        struct Time { int division, ms, x; };
        std::vector<juce::Component*> synced, freeRunning;
        for (const auto& t : { Time { DlyDivL, DlyMsL, 204 }, Time { DlyDivR, DlyMsR, 274 } })
        {
            synced.push_back (&add<ValueBox> ({ t.x, 34, 62, 36 }, delayParam (t.division), accent));
            freeRunning.push_back (&add<Knob> ({ t.x + 2, 8, 58, 73 }, delayParam (t.ms), accent));
        }
        showWhenSynced (delayParam (DlySync), synced, freeRunning);

        add<Switch> ({ 208, 92, 58, 18 }, delayParam (DlySync), accent);
        add<Switch> ({ 208, 116, 90, 18 }, delayParam (DlyPingPong), accent);
        const int top[] { DlyFeedback, DlySpread, DlyWidth }, bottom[] { DlyLowCut, DlyHighCut, DlySmear, DlyMix };
        for (int i = 0; i < 3; ++i) knob (346 + i * 72, 10, delayParam (top[i]), 58);
        for (int i = 0; i < 4; ++i) knob (346 + i * 72, 90, delayParam (bottom[i]), 58);
    }
    void buildCompressor()
    {
        graph ({ compParam (CmpThreshold), compParam (CmpRatio), compParam (CmpGain) }, paintCompressor, 150);
        const int params[] { CmpThreshold, CmpRatio, CmpAttack, CmpRelease, CmpGain };
        for (int i = 0; i < 5; ++i) knob (184 + i * 88, 50, compParam (params[i]), 70);
    }

    std::unique_ptr<ParamWatcher> watcher;
};

class ArpPage : public Panel
{
public:
    explicit ArpPage (GuiContext& c)
        : Panel (c, {}, colours::fx),
          division (add<ValueBox> ({ 112, 8, 66, 40 }, arpParam (ArpDivision), accent)),
          time (add<ValueBox> ({ 112, 8, 66, 40 }, arpParam (ArpTimeMs), accent)),
          watcher (c.processor, { arpParam (ArpSync) }, [this] { showTimeControl(); })
    {
        add<ValueBox> ({ 10, 8, 96, 40 }, arpParam (ArpModeSel), accent);
        add<Switch> ({ 184, 24, 52, 20 }, arpParam (ArpSync), accent);
        add<Knob> ({ 242, 2, 46, 58 }, arpParam (ArpGate), accent);
        add<ValueBox> ({ 296, 8, 58, 40 }, arpParam (ArpOctaves), accent);
        add<ValueBox> ({ 360, 8, 58, 40 }, arpParam (ArpWrap), accent);
        add<ValueBox> ({ 424, 8, 88, 40 }, arpParam (ArpVelocityMode), accent);
        add<Knob> ({ 518, 2, 46, 58 }, kArpSwingParam, accent).setTooltip ("Every second step comes later. 67 % is a triplet feel");
        const auto& info = pageInfo (FxPanel::Arp);
        addCopyPaste (info.tab, info.firstParam, info.numParams, { 640, 8 }, {}, kArpSwingParam);
        for (int half = 0; half < 2; ++half)
            addCopyPaste ("steps", arpStepParam (half * kNumArpSteps / 2, 0), kNumArpSteps / 2 * kStepStride, { 346 + half * 288, 49 }, half == 0 ? "Steps 1-8" : "Steps 9-16");
        showTimeControl();
    }
    void paint (juce::Graphics&) override {}

private:
    void showTimeControl()
    {
        const bool synced = context.processor.getValue (arpParam (ArpSync)) >= 0.5f;
        division.setVisible (synced);
        time.setVisible (! synced);
    }

    ValueBox& division;
    ValueBox& time;
    ParamWatcher watcher;
};
} // namespace

//==============================================================================
FxPanel::FxPanel (GuiContext& c) : Panel (c, {}, colours::fx)
{
    for (int i = 0; i < NumPages; ++i)
    {
        auto& tab = tabs[(size_t) i];
        tab = std::make_unique<Tab> (c, i, [this, i] { showPage (i); });
        tab->setBounds (7, 8 + i * 21, 98, 20);
        addAndMakeVisible (*tab);

        auto& page = pages[(size_t) i];
        if (i == Arp) page = std::make_unique<ArpPage> (c);
        else          page = std::make_unique<FxPage> (c, i);
        page->setBounds (104, 7, 648, 172);
        addChildComponent (*page);
    }
    steps = std::make_unique<StepGrid> (c);
    steps->setBounds (8, 66, 632, 98);
    pages[Arp]->addAndMakeVisible (*steps);

    showPage (Arp);
}

FxPanel::~FxPanel() = default;

void FxPanel::showPage (int page)
{
    current = page;
    for (int i = 0; i < NumPages; ++i)
    {
        tabs[(size_t) i]->setSelected (i == page);
        pages[(size_t) i]->setVisible (i == page);
    }
}

juce::Component& FxPanel::getTab (int page) { return *tabs[(size_t) page]; }

void FxPanel::showModulated (int page, bool isModulated) { tabs[(size_t) page]->setModulated (isModulated); }

ModDest FxPanel::getDestination (int page)
{
    switch (page)
    {
        case Distort: return ModDest::DistAmount;
        case Phase:   return ModDest::PhaserFreq;
        case Room:    return ModDest::ReverbMix;
        case Echo:    return ModDest::DelayMix;
        default:      return ModDest::None;
    }
}

void FxPanel::advance (const Telemetry& t)
{
    steps->setCurrentStep (t.arpStep.load (std::memory_order_relaxed));
}

void FxPanel::paint (juce::Graphics& g)
{
    Panel::paint (g);
    drawWell (g, { 104.0f, 7.0f, 648.0f, 172.0f }, 9.0f);
}

} // namespace miguelo
