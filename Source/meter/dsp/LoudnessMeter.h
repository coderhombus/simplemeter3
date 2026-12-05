#pragma once

#include "dsp/KWeighting.h"
#include "dsp/LoudnessWindow.h"
#include "dsp/Lufs.h"
#include "meter/MeterConfig.h"

#include <array>
#include <cstdint>
#include <vector>

namespace asx::meter::dsp
{

/**
    Loudness per ITU-R BS.1770-5 and EBU Tech 3341 ("EBU Mode"), plus loudness range per
    EBU Tech 3342. No JUCE, no allocation after prepare().

    - Each channel is K-weighted (dsp::KWeighting), squared and summed with its channel weight Gi (1.0 front,
      1.41 side/rear surrounds, 0 for LFE; supplied by the caller from the channel layout).
    - The weighted energy is accumulated in 100 ms sub-blocks (counted in samples, so results
      do not depend on the audio block size), each split into 10 ticks of about 10 ms.
      Every tick updates (dsp::LoudnessWindow; a display can move smoothly, EBU asks for 10 Hz):
        momentary   : last 400 ms (40 ticks, rectangular window), ungated
        short-term  : last 3 s (300 ticks), ungated
      At a sub-block boundary the last 40 / 300 ticks are exactly the last 4 / 30 sub-blocks,
      so these are the standard values then. Every completed sub-block updates:
        max M / S   : largest momentary / short-term since the last reset (EBU: reset together
                      with the integrated measurement), over windows entirely after the reset.
                      Taken on the 100 ms grid only (like other meters), not every tick, so the
                      maxima match meters that update at 10 Hz.
        integrated  : 400 ms gating blocks with 75 % overlap (one per sub-block), absolute gate
                      -70 LUFS, relative gate -10 LU below the absolute-gated loudness
        LRA         : short-term values (once the 3 s window has filled), absolute gate -70 LUFS,
                      relative gate -20 LU, then the 10th-95th percentile range (EBU Tech 3342)
    - Integrated and LRA use fixed histograms (0.02 LU bins, -70..+30 LUFS) holding counts and
      exact energy sums, so memory is constant for any programme length. The only approximation
      is which side of a gate threshold the blocks in the one straddling bin fall on.

    L = -0.691 + 10 log10 (sum_i Gi * mean_square_i)   [LUFS]
    Values with nothing to measure yet are -infinity.

    Threads: prepare() non-real-time (allocates the histograms); everything else on the audio
    thread (MeterEngine publishes the results to the UI). Owned by MeterEngine.
*/
class LoudnessMeter
{
public:
    static constexpr int maxChannels = kMaxChannels;
    static constexpr int kTicksPerBlock = asx::dsp::LoudnessWindow::kTicksPer100ms;
    static constexpr int kMomentaryBlocks = asx::dsp::LoudnessWindow::kMomentaryTicks / kTicksPerBlock;
    static constexpr int kShortTermBlocks = asx::dsp::LoudnessWindow::kShortTermTicks / kTicksPerBlock;
    static constexpr int kMomentaryTicks = asx::dsp::LoudnessWindow::kMomentaryTicks;
    static constexpr int kShortTermTicks = asx::dsp::LoudnessWindow::kShortTermTicks;
    static constexpr double kAbsoluteGate = -70.0;
    static constexpr double kHistogramMax = 30.0;
    static constexpr double kBinWidth = 0.02;
    static constexpr int kBins = static_cast<int> ((kHistogramMax - kAbsoluteGate) / kBinWidth);
    static constexpr float kNoValue = asx::dsp::kNoLoudness;

    struct Results
    {
        float momentary = kNoValue, shortTerm = kNoValue, integrated = kNoValue, range = kNoValue;
        float momentaryMax = kNoValue, shortTermMax = kNoValue;
    };

    //==========================================================================
    /** Non-real-time. weights[i] = Gi for channel i (numChannels values; null = all 1.0). */
    void prepare (double sampleRate, int numChannels, const float* weights);

    /** Clears everything: filters, windows, integrated, range, maxima. */
    void resetAll() noexcept;

    /** Clears the programme measurements (integrated, range, max M/S) but keeps the momentary
        and short-term windows, which describe the most recent audio. */
    void resetProgramme() noexcept;

    /** Audio thread. Returns true if at least one tick (about 10 ms) completed (results changed). */
    bool process (const float* const* channelData, int numChannels, int numSamples) noexcept;

    /** Treat a mono input as dual mono (+3.01 dB, as if played on two loudspeakers). */
    void setMonoAsDualMono (bool shouldBeDual) noexcept { monoAsDualMono = shouldBeDual; }

    const Results& getResults() const noexcept { return current; }

    /** Exact integrated loudness from the histogram (also used by tests). */
    float computeIntegrated() const noexcept;

    /** Loudness range (EBU Tech 3342) from the short-term histogram. */
    float computeRange() const noexcept;

private:
    struct Bin { double energy = 0.0; std::uint64_t count = 0; };
    struct UsedRange
    {
        int lo = kBins, hi = -1;
        bool empty() const noexcept { return hi < lo; }
        void include (int b) noexcept;
    };

    static int binIndexFor (double lufs) noexcept;
    static double binCentre (int b) noexcept { return kAbsoluteGate + (b + 0.5) * kBinWidth; }

    /** End (in samples from the sub-block start) of tick t; the last one ends the sub-block. */
    std::int64_t tickEnd (int t) const noexcept { return (subBlockLength * (t + 1)) / kTicksPerBlock; }

    void completeTick (bool onSubBlockBoundary) noexcept;
    void completeSubBlock (double meanEnergy) noexcept;

    double fs = 48000.0;
    int channels = 0;
    asx::dsp::KWeighting filter;
    std::int64_t subBlockLength = 4800;
    std::int64_t subBlockCount = 0;
    double subBlockEnergy = 0.0;
    bool monoAsDualMono = false;
    std::array<float, maxChannels> channelWeight {};
    std::array<asx::dsp::KWeightingState, maxChannels> filterState {};
    std::array<double, kShortTermBlocks> recent {};
    asx::dsp::LoudnessWindow window;
    int tickIndex = 0;
    double tickEnergy = 0.0;
    int recentPos = 0;
    std::int64_t completedSubBlocks = 0;  // since resetAll (windows)
    std::int64_t programmeSubBlocks = 0;  // since resetProgramme (integrated / range)
    std::vector<Bin> integratedHist, rangeHist;
    UsedRange integratedBins, rangeBins;
    Results current;
};

} // namespace asx::meter::dsp
