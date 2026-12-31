// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — minimal portable 4-lane SIMD wrapper (SSE2 / NEON / scalar).
//
// Only what the DSP core needs: it keeps the engine free of other libraries and
// lets one source file run at full speed on Intel/AMD and Apple Silicon.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
 #define MIGUELO_SSE2 1
 #include <emmintrin.h>
#elif defined(__ARM_NEON) || defined(__aarch64__) || defined(_M_ARM64)
 #define MIGUELO_NEON 1
 #include <arm_neon.h>
#else
 #define MIGUELO_SCALAR_SIMD 1
#endif

#if defined(_MSC_VER)
 #define MIGUELO_INLINE __forceinline
#else
 #define MIGUELO_INLINE inline __attribute__((always_inline))
#endif

namespace miguelo
{

//==============================================================================
/** Four packed floats. Comparison results are full-lane masks usable with select(). */
struct f32x4
{
#if MIGUELO_SSE2
    __m128 v;
#elif MIGUELO_NEON
    float32x4_t v;
#else
    float v[4];
#endif

    static MIGUELO_INLINE f32x4 zero() { return set1 (0.0f); }

    static MIGUELO_INLINE f32x4 set1 (float x)
    {
#if MIGUELO_SSE2
        return { _mm_set1_ps (x) };
#elif MIGUELO_NEON
        return { vdupq_n_f32 (x) };
#else
        return { { x, x, x, x } };
#endif
    }

    static MIGUELO_INLINE f32x4 set (float a, float b, float c, float d)
    {
#if MIGUELO_SSE2
        return { _mm_setr_ps (a, b, c, d) };
#elif MIGUELO_NEON
        const float t[4] { a, b, c, d };
        return { vld1q_f32 (t) };
#else
        return { { a, b, c, d } };
#endif
    }

    /** Unaligned load. */
    static MIGUELO_INLINE f32x4 load (const float* p)
    {
#if MIGUELO_SSE2
        return { _mm_loadu_ps (p) };
#elif MIGUELO_NEON
        return { vld1q_f32 (p) };
#else
        return { { p[0], p[1], p[2], p[3] } };
#endif
    }

    /** Unaligned store. */
    MIGUELO_INLINE void store (float* p) const
    {
#if MIGUELO_SSE2
        _mm_storeu_ps (p, v);
#elif MIGUELO_NEON
        vst1q_f32 (p, v);
#else
        for (int i = 0; i < 4; ++i) p[i] = v[i];
#endif
    }

    /** Horizontal sum of the four lanes. */
    MIGUELO_INLINE float sum() const
    {
#if MIGUELO_SSE2
        const __m128 shuf = _mm_shuffle_ps (v, v, _MM_SHUFFLE (2, 3, 0, 1));
        const __m128 sums = _mm_add_ps (v, shuf);
        return _mm_cvtss_f32 (_mm_add_ss (sums, _mm_movehl_ps (shuf, sums)));
#elif MIGUELO_NEON && (defined(__aarch64__) || defined(_M_ARM64))
        return vaddvq_f32 (v);
#elif MIGUELO_NEON
        const float32x2_t s = vadd_f32 (vget_low_f32 (v), vget_high_f32 (v));
        return vget_lane_f32 (vpadd_f32 (s, s), 0);
#else
        return v[0] + v[1] + v[2] + v[3];
#endif
    }

    MIGUELO_INLINE float lane (int i) const
    {
        float t[4];
        store (t);
        return t[i];
    }
};

//==============================================================================
/** Four packed unsigned 32-bit integers (used for wrapping phase accumulators). */
struct u32x4
{
#if MIGUELO_SSE2
    __m128i v;
#elif MIGUELO_NEON
    uint32x4_t v;
#else
    uint32_t v[4];
#endif

    static MIGUELO_INLINE u32x4 set1 (uint32_t x)
    {
#if MIGUELO_SSE2
        return { _mm_set1_epi32 ((int) x) };
#elif MIGUELO_NEON
        return { vdupq_n_u32 (x) };
#else
        return { { x, x, x, x } };
#endif
    }

    static MIGUELO_INLINE u32x4 load (const uint32_t* p)
    {
#if MIGUELO_SSE2
        return { _mm_loadu_si128 (reinterpret_cast<const __m128i*> (p)) };
#elif MIGUELO_NEON
        return { vld1q_u32 (p) };
#else
        return { { p[0], p[1], p[2], p[3] } };
#endif
    }

    MIGUELO_INLINE void store (uint32_t* p) const
    {
#if MIGUELO_SSE2
        _mm_storeu_si128 (reinterpret_cast<__m128i*> (p), v);
#elif MIGUELO_NEON
        vst1q_u32 (p, v);
#else
        for (int i = 0; i < 4; ++i) p[i] = v[i];
#endif
    }

    /** Logical shift right of every lane by n bits (0 <= n < 32). */
    MIGUELO_INLINE u32x4 shr (int n) const
    {
#if MIGUELO_SSE2
        return { _mm_srl_epi32 (v, _mm_cvtsi32_si128 (n)) };
#elif MIGUELO_NEON
        return { vshlq_u32 (v, vdupq_n_s32 (-n)) };
#else
        return { { v[0] >> n, v[1] >> n, v[2] >> n, v[3] >> n } };
#endif
    }

    /** Converts to float interpreting the lanes as SIGNED ints (values must be < 2^31). */
    MIGUELO_INLINE f32x4 toFloatSigned() const
    {
#if MIGUELO_SSE2
        return { _mm_cvtepi32_ps (v) };
#elif MIGUELO_NEON
        return { vcvtq_f32_s32 (vreinterpretq_s32_u32 (v)) };
#else
        return { { (float) (int32_t) v[0], (float) (int32_t) v[1], (float) (int32_t) v[2], (float) (int32_t) v[3] } };
#endif
    }
};

//==============================================================================
#if MIGUELO_SSE2
MIGUELO_INLINE f32x4 operator+ (f32x4 a, f32x4 b) { return { _mm_add_ps (a.v, b.v) }; }
MIGUELO_INLINE f32x4 operator- (f32x4 a, f32x4 b) { return { _mm_sub_ps (a.v, b.v) }; }
MIGUELO_INLINE f32x4 operator* (f32x4 a, f32x4 b) { return { _mm_mul_ps (a.v, b.v) }; }
MIGUELO_INLINE f32x4 operator/ (f32x4 a, f32x4 b) { return { _mm_div_ps (a.v, b.v) }; }
MIGUELO_INLINE f32x4 min (f32x4 a, f32x4 b) { return { _mm_min_ps (a.v, b.v) }; }
MIGUELO_INLINE f32x4 max (f32x4 a, f32x4 b) { return { _mm_max_ps (a.v, b.v) }; }
MIGUELO_INLINE f32x4 abs (f32x4 a) { return { _mm_andnot_ps (_mm_set1_ps (-0.0f), a.v) }; }
MIGUELO_INLINE f32x4 sqrt (f32x4 a) { return { _mm_sqrt_ps (a.v) }; }
MIGUELO_INLINE f32x4 operator< (f32x4 a, f32x4 b) { return { _mm_cmplt_ps (a.v, b.v) }; }
MIGUELO_INLINE f32x4 operator> (f32x4 a, f32x4 b) { return { _mm_cmpgt_ps (a.v, b.v) }; }
/** Lane-wise mask ? a : b. */
MIGUELO_INLINE f32x4 select (f32x4 mask, f32x4 a, f32x4 b)
{
    return { _mm_or_ps (_mm_and_ps (mask.v, a.v), _mm_andnot_ps (mask.v, b.v)) };
}
/** a * b + c */
MIGUELO_INLINE f32x4 mulAdd (f32x4 a, f32x4 b, f32x4 c) { return { _mm_add_ps (_mm_mul_ps (a.v, b.v), c.v) }; }
MIGUELO_INLINE u32x4 operator+ (u32x4 a, u32x4 b) { return { _mm_add_epi32 (a.v, b.v) }; }
MIGUELO_INLINE u32x4 operator& (u32x4 a, u32x4 b) { return { _mm_and_si128 (a.v, b.v) }; }
MIGUELO_INLINE void transpose (f32x4& a, f32x4& b, f32x4& c, f32x4& d) { _MM_TRANSPOSE4_PS (a.v, b.v, c.v, d.v); }

#elif MIGUELO_NEON
MIGUELO_INLINE f32x4 operator+ (f32x4 a, f32x4 b) { return { vaddq_f32 (a.v, b.v) }; }
MIGUELO_INLINE f32x4 operator- (f32x4 a, f32x4 b) { return { vsubq_f32 (a.v, b.v) }; }
MIGUELO_INLINE f32x4 operator* (f32x4 a, f32x4 b) { return { vmulq_f32 (a.v, b.v) }; }
 #if defined(__aarch64__) || defined(_M_ARM64)
MIGUELO_INLINE f32x4 operator/ (f32x4 a, f32x4 b) { return { vdivq_f32 (a.v, b.v) }; }
MIGUELO_INLINE f32x4 sqrt (f32x4 a) { return { vsqrtq_f32 (a.v) }; }
MIGUELO_INLINE f32x4 mulAdd (f32x4 a, f32x4 b, f32x4 c) { return { vfmaq_f32 (c.v, a.v, b.v) }; }
 #else
MIGUELO_INLINE f32x4 operator/ (f32x4 a, f32x4 b)
{
    float32x4_t r = vrecpeq_f32 (b.v);
    r = vmulq_f32 (vrecpsq_f32 (b.v, r), r);
    r = vmulq_f32 (vrecpsq_f32 (b.v, r), r);
    return { vmulq_f32 (a.v, r) };
}
MIGUELO_INLINE f32x4 sqrt (f32x4 a)
{
    float t[4];
    a.store (t);
    return f32x4::set (std::sqrt (t[0]), std::sqrt (t[1]), std::sqrt (t[2]), std::sqrt (t[3]));
}
MIGUELO_INLINE f32x4 mulAdd (f32x4 a, f32x4 b, f32x4 c) { return { vmlaq_f32 (c.v, a.v, b.v) }; }
 #endif
MIGUELO_INLINE f32x4 min (f32x4 a, f32x4 b) { return { vminq_f32 (a.v, b.v) }; }
MIGUELO_INLINE f32x4 max (f32x4 a, f32x4 b) { return { vmaxq_f32 (a.v, b.v) }; }
MIGUELO_INLINE f32x4 abs (f32x4 a) { return { vabsq_f32 (a.v) }; }
MIGUELO_INLINE f32x4 operator< (f32x4 a, f32x4 b) { return { vreinterpretq_f32_u32 (vcltq_f32 (a.v, b.v)) }; }
MIGUELO_INLINE f32x4 operator> (f32x4 a, f32x4 b) { return { vreinterpretq_f32_u32 (vcgtq_f32 (a.v, b.v)) }; }
MIGUELO_INLINE f32x4 select (f32x4 mask, f32x4 a, f32x4 b) { return { vbslq_f32 (vreinterpretq_u32_f32 (mask.v), a.v, b.v) }; }
MIGUELO_INLINE u32x4 operator+ (u32x4 a, u32x4 b) { return { vaddq_u32 (a.v, b.v) }; }
MIGUELO_INLINE u32x4 operator& (u32x4 a, u32x4 b) { return { vandq_u32 (a.v, b.v) }; }
MIGUELO_INLINE void transpose (f32x4& a, f32x4& b, f32x4& c, f32x4& d)
{
    const float32x4x2_t ab = vtrnq_f32 (a.v, b.v);
    const float32x4x2_t cd = vtrnq_f32 (c.v, d.v);
    a.v = vcombine_f32 (vget_low_f32 (ab.val[0]), vget_low_f32 (cd.val[0]));
    b.v = vcombine_f32 (vget_low_f32 (ab.val[1]), vget_low_f32 (cd.val[1]));
    c.v = vcombine_f32 (vget_high_f32 (ab.val[0]), vget_high_f32 (cd.val[0]));
    d.v = vcombine_f32 (vget_high_f32 (ab.val[1]), vget_high_f32 (cd.val[1]));
}

#else // scalar fallback -------------------------------------------------------
 #define MIGUELO_LANES(expr) { f32x4 r; for (int i = 0; i < 4; ++i) r.v[i] = (expr); return r; }
namespace detail
{
    inline float maskf (bool b) { const uint32_t u = b ? 0xffffffffu : 0u; float f; std::memcpy (&f, &u, 4); return f; }
    inline bool  isSet (float f) { uint32_t u; std::memcpy (&u, &f, 4); return u != 0; }
}
inline f32x4 operator+ (f32x4 a, f32x4 b) MIGUELO_LANES (a.v[i] + b.v[i])
inline f32x4 operator- (f32x4 a, f32x4 b) MIGUELO_LANES (a.v[i] - b.v[i])
inline f32x4 operator* (f32x4 a, f32x4 b) MIGUELO_LANES (a.v[i] * b.v[i])
inline f32x4 operator/ (f32x4 a, f32x4 b) MIGUELO_LANES (a.v[i] / b.v[i])
inline f32x4 min (f32x4 a, f32x4 b) MIGUELO_LANES (std::min (a.v[i], b.v[i]))
inline f32x4 max (f32x4 a, f32x4 b) MIGUELO_LANES (std::max (a.v[i], b.v[i]))
inline f32x4 abs (f32x4 a) MIGUELO_LANES (std::fabs (a.v[i]))
inline f32x4 sqrt (f32x4 a) MIGUELO_LANES (std::sqrt (a.v[i]))
inline f32x4 operator< (f32x4 a, f32x4 b) MIGUELO_LANES (detail::maskf (a.v[i] < b.v[i]))
inline f32x4 operator> (f32x4 a, f32x4 b) MIGUELO_LANES (detail::maskf (a.v[i] > b.v[i]))
inline f32x4 select (f32x4 m, f32x4 a, f32x4 b) MIGUELO_LANES (detail::isSet (m.v[i]) ? a.v[i] : b.v[i])
inline f32x4 mulAdd (f32x4 a, f32x4 b, f32x4 c) MIGUELO_LANES (a.v[i] * b.v[i] + c.v[i])
inline u32x4 operator+ (u32x4 a, u32x4 b) { u32x4 r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] + b.v[i]; return r; }
inline u32x4 operator& (u32x4 a, u32x4 b) { u32x4 r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] & b.v[i]; return r; }
inline void transpose (f32x4& a, f32x4& b, f32x4& c, f32x4& d)
{
    f32x4 m[4] { a, b, c, d }, t[4];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            t[i].v[j] = m[j].v[i];
    a = t[0]; b = t[1]; c = t[2]; d = t[3];
}
 #undef MIGUELO_LANES
#endif

MIGUELO_INLINE f32x4& operator+= (f32x4& a, f32x4 b) { a = a + b; return a; }
MIGUELO_INLINE f32x4& operator-= (f32x4& a, f32x4 b) { a = a - b; return a; }
MIGUELO_INLINE f32x4& operator*= (f32x4& a, f32x4 b) { a = a * b; return a; }
MIGUELO_INLINE u32x4& operator+= (u32x4& a, u32x4 b) { a = a + b; return a; }
MIGUELO_INLINE f32x4 operator* (f32x4 a, float b) { return a * f32x4::set1 (b); }
MIGUELO_INLINE f32x4 operator* (float a, f32x4 b) { return f32x4::set1 (a) * b; }

MIGUELO_INLINE f32x4 clamp (f32x4 x, f32x4 lo, f32x4 hi) { return min (max (x, lo), hi); }

/** Smooth saturator: rational tanh approximation, exact +-1 beyond |x| = 3. */
MIGUELO_INLINE f32x4 tanhApprox (f32x4 x)
{
    const f32x4 c = clamp (x, f32x4::set1 (-3.0f), f32x4::set1 (3.0f));
    const f32x4 c2 = c * c;
    return c * (f32x4::set1 (27.0f) + c2) / (f32x4::set1 (27.0f) + c2 * 9.0f);
}

//==============================================================================
/** Enables flush-to-zero / denormals-are-zero for the current scope. */
class ScopedFlushDenormals
{
public:
#if MIGUELO_SSE2
    ScopedFlushDenormals() : saved (_mm_getcsr()) { _mm_setcsr (saved | 0x8040u); }
    ~ScopedFlushDenormals() { _mm_setcsr (saved); }
private:
    unsigned int saved;
#elif defined(__aarch64__) && ! defined(_MSC_VER)
    ScopedFlushDenormals()
    {
        asm volatile ("mrs %0, fpcr" : "=r" (saved));
        const uint64_t on = saved | (1ull << 24);
        asm volatile ("msr fpcr, %0" : : "r" (on));
    }
    ~ScopedFlushDenormals() { asm volatile ("msr fpcr, %0" : : "r" (saved)); }
private:
    uint64_t saved = 0;
#else
    ScopedFlushDenormals() {}
#endif
    ScopedFlushDenormals (const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator= (const ScopedFlushDenormals&) = delete;
};

} // namespace miguelo
