#pragma once

#include "meter/MeterConfig.h"

#include <array>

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
    The implementation is chosen in TruePeakDetector.cpp; build with ASX_TRUEPEAK_FORCE_SCALAR
    to use the portable path (benchmark comparison).

    Threads: one thread at a time (the audio thread; MeterEngine owns it and resets it from
    prepare()). Owned by MeterEngine.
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

    /** Which implementation process() uses: "SSE2", "NEON" or "scalar" (diagnostics, benchmark). */
    static const char* simdName() noexcept;

    void reset() noexcept
    {
        for (auto& h : history)
            h = ChannelHistory {};
    }

    /** Largest true-peak magnitude (linear) of this block for one channel. Non-finite samples
        are treated as 0. Audio thread; no allocation. */
    float process (int channel, const float* samples, int numSamples) noexcept;

    /** Reference implementation (also the fallback). Public for tests: SIMD must match it. */
    float processScalarForTest (int channel, const float* samples, int numSamples) noexcept;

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

    static float processScalar (ChannelHistory& h, const float* samples, int numSamples) noexcept;
    static float processSimd (ChannelHistory& h, const float* samples, int numSamples) noexcept;

    std::array<ChannelHistory, maxChannels> history {};
};

} // namespace asx::meter::dsp
