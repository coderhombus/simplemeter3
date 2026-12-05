#pragma once

/**
    The K-weighting filter of ITU-R BS.1770 (Annex 1): a high shelf (head effects) followed by
    the RLB high-pass, two biquads in double precision. No JUCE, no allocation.

    One `KWeighting` (coefficients) per sample rate, one `KWeightingState` per channel:

        const auto k = dsp::KWeighting::forSampleRate (sampleRate);  // prepare: once
        energy += weight * state[ch].sumOfSquares (k, samples, numSamples); // audio thread

    Threads: forSampleRate() anywhere (it is pure); a state belongs to one thread (the audio
    thread) and is a plain value (reset by assigning `{}`). Both are members of their user
    (e.g. meter::dsp::LoudnessMeter: one coefficient set, one state per channel).
*/
namespace asx::dsp
{
/** Filter coefficients for one sample rate, derived from the analogue prototypes (as in
    libebur128); at 48 kHz they reproduce the Recommendation's tables. a0 is normalised to 1. */
struct KWeighting
{
    double shelfB[3] {}, shelfA[3] {}; // stage 1: high shelf
    double hpB[3] {}, hpA[3] {};       // stage 2: RLB high-pass

    static KWeighting forSampleRate (double sampleRate) noexcept;
};

/** One channel's filter memory (transposed direct form II). */
struct KWeightingState
{
    double s1 = 0, s2 = 0, h1 = 0, h2 = 0;

    /** Filters `count` samples and returns the sum of the squared output. Non-finite input
        counts as 0; denormals are flushed from the state at the end. Audio thread. */
    double sumOfSquares (const KWeighting& filter, const float* samples, int count) noexcept;
};
} // namespace asx::dsp
