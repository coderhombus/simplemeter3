#pragma once

#include "meter/MeterConfig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// ASX_TRUEPEAK_FORCE_SCALAR: use the portable path (benchmark comparison).
#if defined(ASX_TRUEPEAK_FORCE_SCALAR)
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
 #include <emmintrin.h>
 #define ASX_TRUEPEAK_SSE 1
#elif defined(__ARM_NEON) || defined(__ARM_NEON__) || defined(_M_ARM64)
 #include <arm_neon.h>
 #define ASX_TRUEPEAK_NEON 1
#endif

namespace asx::meter::dsp
{

/**
    True-peak level per ITU-R BS.1770 Annex 2: the signal is oversampled x4 with the
    Recommendation's 48-tap polyphase FIR (4 phases x 12 taps) and the largest absolute value
    of the oversampled signal is taken. The original sample is included too, so the result is
    never below the sample peak.

    The filter is defined relative to the sample rate, so it is used at every rate (x4 at 48 kHz
    is the Recommendation's minimum; higher rates simply oversample further than required).

    All four phases are computed together, one 4-lane vector per input sample (SSE2 on x86,
    NEON on ARM / Apple silicon, scalar otherwise; identical arithmetic order, see
    processScalar()). No allocation; state is a 24-float mirrored history per channel.
*/
class TruePeakDetector
{
public:
    static constexpr int maxChannels = kMaxChannels;
    static constexpr int kTaps = 12;
    static constexpr int kPhases = 4;

    /** Coefficients by tap, then phase: kCoefficients[tap][phase]. Tap 0 multiplies the
        newest sample. Values from BS.1770-4 Annex 2 (exact binary fractions). */
    alignas (16) static constexpr float kCoefficients[kTaps][kPhases] = {
        {  0.0017089843750f, -0.0291748046875f, -0.0189208984375f, -0.0083007812500f },
        {  0.0109863281250f,  0.0292968750000f,  0.0330810546875f,  0.0148925781250f },
        { -0.0196533203125f, -0.0517578125000f, -0.0582275390625f, -0.0266113281250f },
        {  0.0332031250000f,  0.0891113281250f,  0.1015625000000f,  0.0476074218750f },
        { -0.0594482421875f, -0.1665039062500f, -0.2003173828125f, -0.1022949218750f },
        {  0.1373291015625f,  0.4650878906250f,  0.7797851562500f,  0.9721679687500f },
        {  0.9721679687500f,  0.7797851562500f,  0.4650878906250f,  0.1373291015625f },
        { -0.1022949218750f, -0.2003173828125f, -0.1665039062500f, -0.0594482421875f },
        {  0.0476074218750f,  0.1015625000000f,  0.0891113281250f,  0.0332031250000f },
        { -0.0266113281250f, -0.0582275390625f, -0.0517578125000f, -0.0196533203125f },
        {  0.0148925781250f,  0.0330810546875f,  0.0292968750000f,  0.0109863281250f },
        { -0.0083007812500f, -0.0189208984375f, -0.0291748046875f,  0.0017089843750f },
    };

    /** Which implementation process() uses (for diagnostics and the benchmark). */
    static constexpr const char* simdName() noexcept
    {
       #if ASX_TRUEPEAK_SSE
        return "SSE2";
       #elif ASX_TRUEPEAK_NEON
        return "NEON";
       #else
        return "scalar";
       #endif
    }

    void reset() noexcept
    {
        for (auto& h : history)
            h = ChannelHistory {};
    }

    /** Largest true-peak magnitude (linear) of this block for one channel. Non-finite samples
        are treated as 0. Audio thread; no allocation. */
    float process (int channel, const float* samples, int numSamples) noexcept
    {
        if (channel < 0 || channel >= maxChannels || samples == nullptr || numSamples <= 0)
            return 0.0f;

       #if ASX_TRUEPEAK_SSE || ASX_TRUEPEAK_NEON
        return processSimd (history[static_cast<std::size_t> (channel)], samples, numSamples);
       #else
        return processScalar (history[static_cast<std::size_t> (channel)], samples, numSamples);
       #endif
    }

    /** Reference implementation (also the fallback). Public for tests: SIMD must match it. */
    float processScalarForTest (int channel, const float* samples, int numSamples) noexcept
    {
        return processScalar (history[static_cast<std::size_t> (channel)], samples, numSamples);
    }

private:
    struct ChannelHistory
    {
        // Mirrored: each sample is written at pos and pos + kTaps, so the 12 newest samples are
        // always contiguous (newest at buffer[pos + kTaps], older ones below it). No modulo.
        alignas (16) float buffer[2 * kTaps] {};
        int pos = 0;

        const float* push (float x) noexcept
        {
            buffer[pos] = x;
            buffer[pos + kTaps] = x;
            const float* newest = buffer + pos + kTaps; // newest[-k] = sample k steps ago
            pos = (pos + 1 == kTaps) ? 0 : pos + 1;
            return newest;
        }
    };

    static float sanitise (float x) noexcept { return std::isfinite (x) ? x : 0.0f; }

    static float processScalar (ChannelHistory& h, const float* samples, int numSamples) noexcept
    {
        float peak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float x = sanitise (samples[i]);
            const float* newest = h.push (x);
            peak = std::max (peak, std::abs (x));

            float acc[kPhases] = {};
            for (int k = 0; k < kTaps; ++k)
                for (int p = 0; p < kPhases; ++p)
                    acc[p] = acc[p] + kCoefficients[k][p] * newest[-k];
            for (float a : acc)
                peak = std::max (peak, std::abs (a));
        }
        return peak;
    }

   #if ASX_TRUEPEAK_SSE
    static float processSimd (ChannelHistory& h, const float* samples, int numSamples) noexcept
    {
        const __m128 absMask = _mm_castsi128_ps (_mm_set1_epi32 (0x7fffffff));
        __m128 peak = _mm_setzero_ps();
        for (int i = 0; i < numSamples; ++i)
        {
            const float x = sanitise (samples[i]);
            const float* newest = h.push (x);
            __m128 acc = _mm_setzero_ps();
            for (int k = 0; k < kTaps; ++k)
                acc = _mm_add_ps (acc, _mm_mul_ps (_mm_load_ps (kCoefficients[k]), _mm_set1_ps (newest[-k])));
            peak = _mm_max_ps (peak, _mm_and_ps (acc, absMask));
            peak = _mm_max_ps (peak, _mm_set1_ps (std::abs (x)));
        }
        alignas (16) float lanes[4];
        _mm_store_ps (lanes, peak);
        return std::max (std::max (lanes[0], lanes[1]), std::max (lanes[2], lanes[3]));
    }
   #elif ASX_TRUEPEAK_NEON
    static float processSimd (ChannelHistory& h, const float* samples, int numSamples) noexcept
    {
        float32x4_t peak = vdupq_n_f32 (0.0f);
        for (int i = 0; i < numSamples; ++i)
        {
            const float x = sanitise (samples[i]);
            const float* newest = h.push (x);
            float32x4_t acc = vdupq_n_f32 (0.0f);
            for (int k = 0; k < kTaps; ++k)
                acc = vaddq_f32 (acc, vmulq_f32 (vld1q_f32 (kCoefficients[k]), vdupq_n_f32 (newest[-k])));
            peak = vmaxq_f32 (peak, vabsq_f32 (acc));
            peak = vmaxq_f32 (peak, vdupq_n_f32 (std::abs (x)));
        }
        const float32x2_t m = vmax_f32 (vget_low_f32 (peak), vget_high_f32 (peak));
        return std::max (vget_lane_f32 (m, 0), vget_lane_f32 (m, 1));
    }
   #endif

    std::array<ChannelHistory, maxChannels> history {};
};

} // namespace asx::meter::dsp
