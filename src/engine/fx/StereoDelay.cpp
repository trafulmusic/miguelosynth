// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "StereoDelay.h"

namespace miguelo
{
namespace
{
constexpr float kSmoothingMs = 20.0f;
constexpr float kFadeMs = 35.0f;
constexpr float kGlideMs = 4.0f, kGlideSpeed = 0.01f;       // larger changes crossfade; 1 % is 17 cents

// Two all-passes in series for each side, (1.5 z^-D - 1) / (1 - 0.5 z^-D). They are louder than their input by up to
// 5/3 each; the gain makes up for that, so that no frequency can grow from repeat to repeat.
constexpr float kAllPassMs[2][2] { { 4.444f, 8.481f }, { 4.989f, 7.937f } };
constexpr float kAllPassFeedback = 0.5f, kSmearedGain = 0.36f;

constexpr float kOpenHz = 28000.0f;     // a high cut from here on is no filter at all

constexpr int kReach = 4;       // neighbours needed by the interpolation, rounded up
constexpr float kSilence = 1.0e-9f;

/** Linear up to +6 dBFS, then bending smoothly towards twice as much. Never amplifies. */
float softLimit (float x)
{
    constexpr float knee = 2.0f;
    const float m = std::max (std::abs (x), knee);
    return x * knee * (2.0f * m - knee) / (m * m);
}
} // namespace

//==============================================================================
void StereoDelay::Line::prepare (int maxDelay)
{
    size = maxDelay + kBlock + 2 * kReach;
    memory.assign ((size_t) (size + kBlock + kReach), 0.0f);
    clear();
}

void StereoDelay::Line::clear()
{
    // Wiping megabytes would stall the audio thread. Counting what has been written since does the same.
    position = kReach;
    age = 0;
    for (int i = 0; i < position; ++i) memory[(size_t) i] = memory[(size_t) (size + i)] = 0.0f;     // for the interpolation
}

void StereoDelay::Line::write (const float* in, int n)
{
    float* const m = memory.data();
    std::copy (in, in + n, m + position);
    const int end = position + n, copies = kBlock + kReach;
    if (end > size)               std::copy (m + size, m + end, m);
    else if (position < copies)   std::copy (m + position, m + std::min (end, copies), m + size + position);
    position = end >= size ? end - size : end;
    age = std::min (age + n, size);
}

void StereoDelay::Line::read (double delay, float slope, float* out, int n) const
{
    const int whole = (int) (delay + 0.5 * (double) slope * n), oldest = whole + 2;
    const float* const in = memory.data() + position - whole + (oldest > position ? size : 0);
    const float first = (float) (delay - whole);
    if (first != 0.0f || slope != 0.0f)
    {
        for (int t = 0; t < n; ++t)
        {
            // Hermite: b and c are the neighbours, a the sample after b, d the one before c
            const float a = in[t + 1], b = in[t], c = in[t - 1], d = in[t - 2];
            const float f = first + slope * (float) t;
            const float rise = c - b, slopeB = 0.5f * (c - a), slopeC = 0.5f * (d - b), c3 = slopeB + slopeC - 2.0f * rise;
            out[t] = ((c3 * f + rise - slopeB - c3) * f + slopeB) * f + b;
        }
    }
    else
        std::copy (in, in + n, out);
    if (whole > age) std::fill (out, out + std::min (n, whole - age), 0.0f);
}

void StereoDelay::Ramp::startBlock (float approach)
{
    value += step * (float) kBlock;
    const float distance = target - value;
    const bool settled = std::abs (distance) < 1.0e-5f;
    if (settled) value = target;
    step = settled ? 0.0f : distance * approach / (float) kBlock;
}

//==============================================================================
void StereoDelay::prepare (double newSampleRate)
{
    sampleRate = (float) newSampleRate;
    const float perMs = 0.001f * sampleRate;
    fade.prepare (newSampleRate);
    smoothing = 1.0f - std::exp (-(float) kBlock / (kSmoothingMs * perMs));
    fadeLength = kBlock * std::max (1, (int) std::lround (kFadeMs * perMs / (float) kBlock));
    longestDelay = (int) std::lround (0.001 * (double) kMaxDelayMs * newSampleRate);

    for (size_t k = 0; k < 2; ++k)
    {
        auto& c = channels[k];
        c.line.prepare (longestDelay);
        for (size_t i = 0; i < c.allPass.size(); ++i)
        {
            c.allPass[i].delay = (int) std::lround (kAllPassMs[k][i] * perMs);
            c.allPass[i].line.prepare (c.allPass[i].delay);
        }
    }
    reset();
}

void StereoDelay::reset()
{
    fade.reset();
    clear();
}

void StereoDelay::clear()
{
    for (auto& c : channels)
    {
        c.line.clear();
        c.low = c.high = 0.0f;
        c.slope = 0.0f;
        c.fadePosition = kNotFading;
        for (auto& a : c.allPass) a.line.clear();
    }
    blockPosition = quietSamples = 0;
    running = false;
}

//==============================================================================
void StereoDelay::setTargets (const DelaySettings& s)
{
    auto unit = [] (float x) { return std::clamp (x, 0.0f, 1.0f); };

    const float feedback = unit (s.feedback), spread = unit (s.spread);
    inLeft.target = s.pingPong ? 0.5f + 0.5f * spread : 1.0f;
    inCross.target = s.pingPong ? 0.5f * spread : 0.0f;
    inRight.target = s.pingPong ? 0.5f - 0.5f * spread : 1.0f;
    straight.target = s.pingPong ? 0.0f : feedback;
    crossed.target = s.pingPong ? feedback : 0.0f;

    auto pole = [this] (float hz) { return std::exp (-2.0f * kPi * hz / sampleRate); };
    lowCut.target = 1.0f - pole (std::clamp (s.lowCutHz, 1.0f, 20000.0f));
    const float highHz = std::clamp (s.highCutHz, 50.0f, kOpenHz);
    highCut.target = 1.0f - pole (highHz) * unit ((kOpenHz - highHz) / (kOpenHz - 20000.0f));
    smear.target = unit (s.smear);

    dry.target = std::cos (0.5f * kPi * unit (s.mix));
    mid.target = 0.5f * (1.0f - dry.target);
    side.target = mid.target * unit (s.width);

    auto samples = [this] (float ms)    // fractions are cut off; the hundredth makes up for the rounding of ms
    {
        return std::clamp ((int) (0.001 * (double) ms * (double) sampleRate + 0.01), kBlock + kReach, longestDelay);
    };
    channels[0].wantedDelay = samples (s.timeLeftMs);
    channels[1].wantedDelay = samples (s.timeRightMs);

    if (running) return;
    running = true;
    for (auto* r : ramps()) r->snap();
    for (auto& c : channels) c.delay = c.wantedDelay;
}

void StereoDelay::updateTime (Channel& c) const
{
    if (c.fadePosition != kNotFading)
    {
        c.fadePosition += kBlock;
        if (c.fadePosition < fadeLength) return;
        c.fadePosition = kNotFading;
        c.delay = c.nextDelay;
    }
    c.delay += (double) c.slope * kBlock;
    c.slope = 0.0f;

    const double gap = c.wantedDelay - c.delay, distance = std::abs (gap);
    if (distance < 1.0e-6)
        c.delay = c.wantedDelay;
    else if (distance > 0.001 * (double) (kGlideMs * sampleRate))
    {
        c.nextDelay = c.wantedDelay;
        c.fadePosition = 0;
    }
    else
    {
        // Slows down on arrival, and lands exactly on a whole number of samples
        const double speed = std::clamp (distance / (0.05 * (double) sampleRate), 0.0005, (double) kGlideSpeed);
        c.slope = (float) std::copysign (std::min (speed, distance / kBlock), gap);
    }
}

//==============================================================================
void StereoDelay::process (float* left, float* right, int n, const DelaySettings& settings)
{
    if (! fade.begin (settings.on))
    {
        if (running) clear();
        return;
    }
    if (! running && isSilent (left, n) && isSilent (right, n))
    {
        fade.reset();       // nothing to hear: the next sound finds the effect fully on
        return;
    }
    setTargets (settings);

    while (n > 0)
    {
        if (blockPosition == 0)
        {
            for (auto* r : ramps()) r->startBlock (smoothing);
            for (auto& c : channels) updateTime (c);
        }
        const int now = std::min (n, kBlock - blockPosition);
        render (left, right, now);
        blockPosition = (blockPosition + now) % kBlock;
        left += now;
        right += now;
        n -= now;
    }
    if (quietSamples > 2 * longestDelay) clear();
}

void StereoDelay::render (float* left, float* right, int n)
{
    const int first = blockPosition;
    Samples echoL, echoR, inL, inR, amount;
    readEcho (channels[0], echoL.data(), n);
    readEcho (channels[1], echoR.data(), n);
    cutEchoes (echoL.data(), echoR.data(), n);
    smearEcho (channels[0], echoL.data(), n);
    smearEcho (channels[1], echoR.data(), n);

    for (int t = 0; t < n; ++t) amount[(size_t) t] = fade.next();
    float loudest = 0.0f;
    for (int t = 0; t < n; ++t)
    {
        const size_t i = (size_t) t;
        const float keep = straight.at (first + t), swap = crossed.at (first + t);
        const float l = amount[i] * left[t], r = amount[i] * right[t];      // a cut-off beginning would click in every echo
        inL[i] = softLimit (keep * echoL[i] + swap * echoR[i]) + inLeft.at (first + t) * l + inCross.at (first + t) * r;
        inR[i] = softLimit (keep * echoR[i] + swap * echoL[i]) + inRight.at (first + t) * r;
        loudest = std::max (loudest, std::max (std::abs (inL[i]), std::abs (inR[i])));
    }
    channels[0].line.write (inL.data(), n);
    channels[1].line.write (inR.data(), n);
    quietSamples = loudest < kSilence ? quietSamples + n : 0;

    for (int t = 0; t < n; ++t)
    {
        const size_t i = (size_t) t;
        const float m = mid.at (first + t) * (echoL[i] + echoR[i]), s = side.at (first + t) * (echoL[i] - echoR[i]);
        const float dryChange = dry.at (first + t) - 1.0f;
        left[t] += amount[i] * (dryChange * left[t] + m + s);
        right[t] += amount[i] * (dryChange * right[t] + m - s);
    }
}

void StereoDelay::readEcho (const Channel& c, float* out, int n) const
{
    const int first = blockPosition;
    c.line.read (c.delay + (double) c.slope * first, c.slope, out, n);
    if (c.fadePosition != kNotFading)
    {
        Samples next;
        c.line.read (c.nextDelay, 0.0f, next.data(), n);
        const float step = 1.0f / (float) fadeLength;
        for (int t = 0; t < n; ++t) out[t] = lerp (out[t], next[(size_t) t], step * (float) (c.fadePosition + first + t));
    }
}

/** Both filters of both sides in one loop: recursions are slow, but four of them take no longer than one. */
void StereoDelay::cutEchoes (float* left, float* right, int n)
{
    auto& l = channels[0];
    auto& r = channels[1];
    float lowL = l.low, highL = l.high, lowR = r.low, highR = r.high;
    for (int t = 0; t < n; ++t)
    {
        const float low = lowCut.at (blockPosition + t), high = highCut.at (blockPosition + t);
        lowL = (1.0f - low) * lowL + low * left[t];
        lowR = (1.0f - low) * lowR + low * right[t];
        left[t] = highL = (1.0f - high) * highL + high * (left[t] - lowL);
        right[t] = highR = (1.0f - high) * highR + high * (right[t] - lowR);
    }
    l.low = lowL;
    l.high = highL;
    r.low = lowR;
    r.high = highR;
}

/** The all-passes run even without smear: they have to be full of sound when it is turned up. */
void StereoDelay::smearEcho (Channel& c, float* echo, int n) const
{
    Samples x;
    std::copy (echo, echo + n, x.data());
    for (auto& a : c.allPass)
    {
        Samples delayed, in;
        a.line.read (a.delay, 0.0f, delayed.data(), n);
        for (size_t t = 0; t < (size_t) n; ++t)
        {
            in[t] = x[t] + kAllPassFeedback * delayed[t];
            x[t] = delayed[t] - x[t];
        }
        a.line.write (in.data(), n);
    }
    for (int t = 0; t < n; ++t) echo[t] += smear.at (blockPosition + t) * (kSmearedGain * x[(size_t) t] - echo[t]);
}

} // namespace miguelo
