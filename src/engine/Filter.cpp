// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Filter.h"

#include <complex>
#include <cstring>

namespace miguelo
{
namespace
{
constexpr float kMaxCutoffHz = 22028.0f;
constexpr float kFeedback = 3.5f;        // of a resonance of 1; the ladder starts to oscillate at 4
// The gain into the saturation is proportional to the drive, but never less than kCleanInput. The gain after it makes up
// for all of that without drive and for nothing at full drive, geometrically in between
constexpr float kFullInput = 3.85f, kCleanInput = 0.154f;
// High and band passes have this level next to the low passes without drive. The further the drive goes into the saturation,
// the more they stay behind: by 1 + fall x (gain into the saturation - kCleanInput)
constexpr float kBandLevel12 = 1.5f, kBandLevel24 = 3.2f, kBandFall = 0.2f, kHighFall = 1.4f;
constexpr double kModelRate = 88200.0;   // of the ladder in discrete time that gives the high and band passes their shape
constexpr int   kRounds = 2;             // of the solver, per sample
constexpr float kIdle = 1.0e-4f;         // a trace of signal, so that the ladder can start oscillating
constexpr float kFadeSeconds = 0.005f;   // from one type or slope to another

/** The saturation is tanh, as a fraction. Everything here uses it divided by its argument:
    over / under is 1 for small signals and 1 / |v| from 3 on. */
struct Saturation
{
    MIGUELO_INLINE explicit Saturation (f32x4 v)
    {
        const f32x4 m = abs (v), square = m * m, inside = m < f32x4::set1 (3.0f), top = f32x4::set1 (27.0f);
        over = select (inside, top + square, f32x4::set1 (1.0f));
        under = select (inside, mulAdd (f32x4::set1 (9.0f), square, top), m);
    }
    f32x4 over, under;
};

/** The three stages in the middle, y' = g (saturate (previous) - saturate (y)), as slopes: of its input plus its
    memory, a stage has `out` at its output and hands on `pass`. */
struct Middle
{
    /** Linear stages, for the filter without Warm Drive. */
    MIGUELO_INLINE explicit Middle (f32x4 g)
    {
        const f32x4 one = f32x4::set1 (1.0f);
        pass1 = pass2 = pass3 = g / (one + g);
        out1 = out2 = out3 = one - pass1;
    }

    /** Stages that saturate, with v1 .. v3 at their outputs; inner = 0 .. 1 fades the saturation in. */
    MIGUELO_INLINE Middle (f32x4 g, f32x4 inner, f32x4 v1, f32x4 v2, f32x4 v3)
    {
        const f32x4 one = f32x4::set1 (1.0f);
        const auto pass = [g, inner] (const Saturation& s)
        {
            const f32x4 over = g * (s.under - inner * (s.under - s.over));
            return over / (s.under + over);
        };
        pass1 = pass (Saturation (v1));
        pass2 = pass (Saturation (v2));
        pass3 = pass (Saturation (v3));
        out1 = one - pass1;
        out2 = one - pass2;
        out3 = one - pass3;
    }

    f32x4 out1, out2, out3, pass1, pass2, pass3;
};

struct Lane { float g, k, lead, input, inner, dry, taps[5]; };

Lane decodeLane (const FilterBlock& f, bool warm, double rate)
{
    const float cutoff = std::clamp (f.cutoffHz, 1.0f, std::min (kMaxCutoffHz, (float) (0.45 * rate)));
    Lane l {};
    l.g = (float) std::tan (kPiD * cutoff / rate);
    l.k = kFeedback * std::max (0.0f, f.reso);
    l.input = std::max (kCleanInput, kFullInput * f.drive);
    l.inner = warm ? 1.0f : 0.0f;

    const float loudness = l.input * std::pow (kCleanInput, f.drive - 1.0f); // for quiet signals: 1 without drive, 4.8 at half drive
    if (f.type == FilterType::Bypass) { l.dry = 1.0f; return l; }
    if (f.type == FilterType::LowPass) { l.taps[f.slope24 ? 4 : 2] = loudness; return l; }

    /*  High and band passes subtract stages from each other, so what is left depends on how the stages run
        in time. Their shape is that of a ladder in discrete time at kModelRate, with plain one-pole smoothers,
            E = (1 - p) / (1 - p / z),
        in some places averaged with their last value. The trapezoidal stages T here have the same pole when
        their gain is t = (1 - p) / (1 + p), and then
            E = t + (1 - t) T   and   (average of E and its last value) = T,
        which turns every mix of smoothers into weights of x0 and the stages:
            HP12 = 1 - 2 E + E T              HP24 = 1 - 3 E + 3 E T - E E T
            BP12 = E (1 - T)                  BP24 = E E (1 - E) (1 - T)
        The averages delay what the high passes subtract: they let through a trace of the low end, its
        derivative over 5.7 (HP12) or 11.3 microseconds (HP24), whatever the cutoff. From a cutoff of about
        10 kHz on, x0 changes its sign in the HP24. A high pass whose cutoff is pushed beyond kMaxCutoffHz keeps
        its shape and closes by 12 dB per octave.
        The feedback of such a ladder is E^4, one and a half of its samples late, which is E T^3 here. That turns
        the phase less than the T^4 of the low passes. To make up for it the stages run slower, so that the filter
        still resonates at the cutoff, and the feedback is stronger, so that it oscillates from the same resonance
        on. */
    const double angle = kPiD * cutoff / kModelRate, lag = std::tan (0.25 * (kPiD + angle)); // tan of the phase that T loses at the cutoff
    const float t = (float) (std::tan (angle) / lag), s = 1.0f - t;
    l.g /= (float) lag;
    l.k *= (float) (0.25 * std::cos (angle) * (1.0 + lag * lag) * (1.0 + lag * lag));
    l.lead = t;

    const bool band = f.type == FilterType::BandPass;
    const float beyond = std::max (1.0f, f.cutoffHz / kMaxCutoffHz), closing = 1.0f / (beyond * beyond);
    const float gain = loudness * (! band ? closing : f.slope24 ? kBandLevel24 : kBandLevel12) / (1.0f + (band ? kBandFall : kHighFall) * (l.input - kCleanInput));
    const float mixes[2][2][5] =
    {
        { { t, s - t, -s, 0.0f, 0.0f },
          { s * t * t, 2.0f * s * t * (s - t), s * (s * s - 4.0f * s * t + t * t), 2.0f * s * s * (t - s), s * s * s } },
        { { 1.0f - 2.0f * t, 3.0f * t - 2.0f, s, 0.0f, 0.0f },
          { 1.0f - 3.0f * t, (6.0f - t) * t - 3.0f, s * (3.0f - 2.0f * t), -s * s, 0.0f } }
    };
    for (int i = 0; i < 5; ++i) l.taps[i] = gain * mixes[band ? 0 : 1][f.slope24 ? 1 : 0][i];
    return l;
}
} // namespace

//==============================================================================
VoiceFilter::Settings VoiceFilter::decode (const FilterBlock& a, const FilterBlock& b, bool warm, double rate)
{
    const Lane la = decodeLane (a, warm, rate), lb = decodeLane (b, warm, rate);
    auto pair = [] (float x, float y) { return f32x4::set (x, x, y, y); };
    Settings s { pair (la.g, lb.g), pair (la.k, lb.k), pair (la.lead, lb.lead), pair (la.input, lb.input), pair (la.inner, lb.inner), pair (la.dry, lb.dry), {} };
    for (int i = 0; i < 5; ++i) s.taps[i] = pair (la.taps[i], lb.taps[i]);
    return s;
}

float VoiceFilter::gainAt (double hz, const FilterBlock& f, double internalRate)
{
    const Lane l = decodeLane (f, false, internalRate);
    const std::complex<double> stage = 1.0 / std::complex<double> (1.0, std::tan (kPiD * hz / internalRate) / l.g);
    std::complex<double> y[5] { 1.0 }; // x0 and the stages, for an x0 of 1
    for (size_t i = 1; i < 5; ++i) y[i] = y[i - 1] * stage;
    std::complex<double> sum = 0.0;
    for (size_t i = 0; i < 5; ++i) sum += (double) l.taps[i] * y[i];
    return (float) std::abs ((double) l.dry + sum / (1.0 + (double) l.k * ((1.0 - l.lead) * y[4] + (double) l.lead * y[3])));
}

void VoiceFilter::reset()
{
    for (auto& s : state) s = f32x4::zero();
    for (auto& s : y) s = f32x4::zero();
    state[0] = f32x4::set1 (kIdle);
    fresh = true;
}

void VoiceFilter::process (const FilterBlock& a, const FilterBlock& b, bool warm, double internalRate,
                           float* aL, float* aR, float* bL, float* bR, int n)
{
    Settings target = decode (a, b, warm, internalRate);
    auto kindOf = [] (const FilterBlock& f) { return 2 * (int) f.type + (f.slope24 ? 1 : 0); };
    const int newKind = 8 * kindOf (a) + kindOf (b);
    if (fresh)
    {
        now = target;
        wasWarm = warm;
        fadeLeft = 0.0f;
    }
    else if (newKind != kind) fadeLeft = kFadeSeconds * (float) internalRate;
    fresh = false;
    kind = newKind;
    if (fadeLeft > (float) n) // go only a part of the way in this block
    {
        const f32x4 part = f32x4::set1 ((float) n / fadeLeft);
        auto shorten = [part] (f32x4 from, f32x4& to) { to = from + part * (to - from); };
        shorten (now.g, target.g);
        shorten (now.k, target.k);
        shorten (now.lead, target.lead);
        shorten (now.dry, target.dry);
        for (int t = 0; t < 5; ++t) shorten (now.taps[t], target.taps[t]);
    }
    fadeLeft = std::max (0.0f, fadeLeft - (float) n);
    const bool moving = std::memcmp (now.taps, target.taps, sizeof (now.taps)) != 0 || std::memcmp (&now.dry, &target.dry, sizeof (now.dry)) != 0;
    if (! moving && a.type == FilterType::Bypass && b.type == FilterType::Bypass) return;

    alignas (16) float x[kMaxInternalBlock][4];
    for (int i = 0; i < n; ++i)
    {
        x[i][0] = aL[i];
        x[i][1] = aR[i];
        x[i][2] = bL[i];
        x[i][3] = bR[i];
    }

    const bool inner = warm || wasWarm;
    if (moving) inner ? run<true, true> (target, x, n) : run<true, false> (target, x, n);
    else        inner ? run<false, true> (target, x, n) : run<false, false> (target, x, n);
    now = target;
    wasWarm = warm;

    for (int i = 0; i < n; ++i)
    {
        aL[i] = x[i][0];
        aR[i] = x[i][1];
        bL[i] = x[i][2];
        bR[i] = x[i][3];
    }
}

/** The ladder without a delay in its loop: trapezoidal integration, with every saturation replaced by
    its slope at the solution. Two rounds find that solution to within a fraction of a dB.
    The signals inside keep the scale of the sound; `input` says how far into the curves that is. So
    turning up the drive bends what is in the filter instead of making it jump. */
template <bool movingTaps, bool innerStages>
void VoiceFilter::run (const Settings& target, float (*x)[4], int n)
{
    const f32x4 one = f32x4::set1 (1.0f), two = f32x4::set1 (2.0f), step = f32x4::set1 (1.0f / (float) n);
    auto slopeTo = [step] (f32x4 from, f32x4 to) { return (to - from) * step; };

    f32x4 g = now.g, k = now.k, lead = now.lead, input = now.input, inner = now.inner, dry = now.dry;
    const f32x4 dg = slopeTo (g, target.g), dk = slopeTo (k, target.k), dLead = slopeTo (lead, target.lead);
    const f32x4 dInput = slopeTo (input, target.input), dInner = slopeTo (inner, target.inner), dDry = slopeTo (dry, target.dry);
    f32x4 taps[5], dTaps[5];
    for (int t = 0; t < 5; ++t)
    {
        taps[t] = now.taps[t];
        dTaps[t] = slopeTo (taps[t], target.taps[t]);
    }

    f32x4 s1 = state[0], s2 = state[1], s3 = state[2], s4 = state[3];
    f32x4 y1 = y[0], y2 = y[1], y3 = y[2], y4 = y[3];
    Middle middle = innerStages ? Middle (g, inner, y1 * input, y2 * input, y3 * input) : Middle (g);

    for (int i = 0; i < n; ++i)
    {
        g += dg;
        k += dk;
        lead += dLead;
        input += dInput;
        if constexpr (innerStages) inner += dInner; else middle = Middle (g);

        // The first stage gets saturate (x0) with x0 = u - k ((1 - lead) y4 + lead y3), the last one always saturates
        const f32x4 u = f32x4::load (x[i]), early = k * lead, late = k - early;
        f32x4 x0 = u - late * y4 - early * y3;
        for (int round = 0; round < kRounds; ++round)
        {
            // The first round takes the stages in the middle as the sample before left them
            if constexpr (innerStages) if (round > 0) middle = Middle (g, inner, y1 * input, y2 * input, y3 * input);

            // What the memories of the first stages bring to the input of the third and the fourth, and what x0 does
            const f32x4 stored3 = mulAdd (middle.pass2, mulAdd (middle.pass1, s1, s2), s3), stored4 = mulAdd (middle.pass3, stored3, s4);
            const Saturation first (x0 * input), fourth (y4 * input);
            const f32x4 enter = g * middle.pass1 * middle.pass2 * first.over, leave = middle.pass3 * enter;

            // Solve the loop for x0 and y4 at once
            const f32x4 back3 = early * middle.out3, back4 = late * fourth.under, known = u - back3 * stored3;
            const f32x4 whole = mulAdd (back3, enter, first.under), d4 = mulAdd (g, fourth.over, fourth.under), solution = one / mulAdd (whole, d4, back4 * leave);
            const f32x4 bent = (known * d4 - back4 * stored4) * solution; // x0 / first.under
            x0 = first.under * bent;
            y4 = fourth.under * mulAdd (leave, known, whole * stored4) * solution;

            const f32x4 in1 = mulAdd (g * first.over, bent, s1), in2 = mulAdd (middle.pass1, in1, s2), in3 = mulAdd (middle.pass2, in2, s3);
            y1 = middle.out1 * in1;
            y2 = middle.out2 * in2;
            y3 = middle.out3 * in3;
        }
        s1 = two * y1 - s1;
        s2 = two * y2 - s2;
        s3 = two * y3 - s3;
        s4 = two * y4 - s4;

        if constexpr (movingTaps)
        {
            dry += dDry;
            for (int t = 0; t < 5; ++t) taps[t] += dTaps[t];
        }
        (u * dry + x0 * taps[0] + y1 * taps[1] + y2 * taps[2] + y3 * taps[3] + y4 * taps[4]).store (x[i]);
    }

    state[0] = s1; state[1] = s2; state[2] = s3; state[3] = s4;
    y[0] = y1; y[1] = y2; y[2] = y3; y[3] = y4;
}

} // namespace miguelo
