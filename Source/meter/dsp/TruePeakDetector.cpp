#include "TruePeakDetector.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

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
namespace
{
float sanitise (float x) noexcept { return std::isfinite (x) ? x : 0.0f; }
} // namespace

const char* TruePeakDetector::simdName() noexcept
{
   #if ASX_TRUEPEAK_SSE
    return "SSE2";
   #elif ASX_TRUEPEAK_NEON
    return "NEON";
   #else
    return "scalar";
   #endif
}

float TruePeakDetector::process (int channel, const float* samples, int numSamples) noexcept
{
    if (channel < 0 || channel >= maxChannels || samples == nullptr || numSamples <= 0)
        return 0.0f;
    return processSimd (history[static_cast<std::size_t> (channel)], samples, numSamples);
}

float TruePeakDetector::processScalarForTest (int channel, const float* samples, int numSamples) noexcept
{
    return processScalar (history[static_cast<std::size_t> (channel)], samples, numSamples);
}

float TruePeakDetector::processScalar (ChannelHistory& h, const float* samples, int numSamples) noexcept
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
float TruePeakDetector::processSimd (ChannelHistory& h, const float* samples, int numSamples) noexcept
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
float TruePeakDetector::processSimd (ChannelHistory& h, const float* samples, int numSamples) noexcept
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
#else
float TruePeakDetector::processSimd (ChannelHistory& h, const float* samples, int numSamples) noexcept
{
    return processScalar (h, samples, numSamples);
}
#endif
} // namespace asx::meter::dsp
