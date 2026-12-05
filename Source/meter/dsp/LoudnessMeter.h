#pragma once

#include "meter/MeterConfig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace asx::meter::dsp
{

/** K-weighting filter coefficients (ITU-R BS.1770 Annex 1) for any sample rate, derived from
    the analogue prototypes (same derivation as libebur128); at 48 kHz they reproduce the
    Recommendation's tables. a0 is normalised to 1. */
struct KWeighting
{
    double shelfB[3] {}, shelfA[3] {}; // stage 1: high shelf (head effects)
    double hpB[3] {}, hpA[3] {};       // stage 2: RLB high-pass

    static KWeighting forSampleRate (double fs) noexcept
    {
        constexpr double pi = 3.14159265358979323846;
        KWeighting k;

        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (pi * f0 / fs);
            const double Vh = std::pow (10.0, G / 20.0);
            const double Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            k.shelfB[0] = (Vh + Vb * K / Q + K * K) / a0;
            k.shelfB[1] = 2.0 * (K * K - Vh) / a0;
            k.shelfB[2] = (Vh - Vb * K / Q + K * K) / a0;
            k.shelfA[0] = 1.0;
            k.shelfA[1] = 2.0 * (K * K - 1.0) / a0;
            k.shelfA[2] = (1.0 - K / Q + K * K) / a0;
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (pi * f0 / fs);
            const double a0 = 1.0 + K / Q + K * K;
            k.hpB[0] = 1.0;
            k.hpB[1] = -2.0;
            k.hpB[2] = 1.0;
            k.hpA[0] = 1.0;
            k.hpA[1] = 2.0 * (K * K - 1.0) / a0;
            k.hpA[2] = (1.0 - K / Q + K * K) / a0;
        }
        return k;
    }
};

/**
    Loudness per ITU-R BS.1770-5 and EBU Tech 3341 ("EBU Mode"), plus loudness range per
    EBU Tech 3342. No JUCE, no allocation after prepare().

    - Each channel is K-weighted, squared and summed with its channel weight Gi (1.0 front,
      1.41 side/rear surrounds, 0 for LFE; supplied by the caller from the channel layout).
    - The weighted energy is accumulated in 100 ms sub-blocks (counted in samples, so results
      do not depend on the audio block size), each split into 10 ticks of about 10 ms.
      Every tick updates (so a display can move smoothly; EBU asks for at least 10 Hz):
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
*/
class LoudnessMeter
{
public:
    static constexpr int maxChannels = kMaxChannels;
    static constexpr int kMomentaryBlocks = 4;
    static constexpr int kShortTermBlocks = 30;
    static constexpr int kTicksPerBlock = 10;
    static constexpr int kMomentaryTicks = kMomentaryBlocks * kTicksPerBlock;
    static constexpr int kShortTermTicks = kShortTermBlocks * kTicksPerBlock;
    static constexpr double kAbsoluteGate = -70.0;
    static constexpr double kHistogramMax = 30.0;
    static constexpr double kBinWidth = 0.02;
    static constexpr int kBins = static_cast<int> ((kHistogramMax - kAbsoluteGate) / kBinWidth);
    static constexpr float kNoValue = -std::numeric_limits<float>::infinity();

    struct Results
    {
        float momentary = kNoValue, shortTerm = kNoValue, integrated = kNoValue, range = kNoValue;
        float momentaryMax = kNoValue, shortTermMax = kNoValue;
    };

    static double energyToLufs (double energy) noexcept
    {
        return energy > 0.0 ? -0.691 + 10.0 * std::log10 (energy) : -std::numeric_limits<double>::infinity();
    }

    //==========================================================================
    /** Non-real-time. weights[i] = Gi for channel i (numChannels values; null = all 1.0). */
    void prepare (double sampleRate, int numChannels, const float* weights)
    {
        fs = (sampleRate > 0.0 && std::isfinite (sampleRate)) ? sampleRate : 48000.0;
        channels = std::clamp (numChannels, 0, maxChannels);
        filter = KWeighting::forSampleRate (fs);
        subBlockLength = std::max<std::int64_t> (kTicksPerBlock, std::llround (fs * 0.1));
        for (int ch = 0; ch < maxChannels; ++ch)
            channelWeight[static_cast<std::size_t> (ch)] = (weights != nullptr && ch < channels) ? std::max (0.0f, weights[ch]) : 1.0f;

        integratedHist.assign (static_cast<std::size_t> (kBins), Bin {});
        rangeHist.assign (static_cast<std::size_t> (kBins), Bin {});
        resetAll();
    }

    /** Clears everything: filters, windows, integrated, range, maxima. */
    void resetAll() noexcept
    {
        for (auto& f : filterState)
            f = FilterState {};
        subBlockEnergy = 0.0;
        subBlockCount = 0;
        tickEnergy = 0.0;
        tickIndex = 0;
        // Before the windows have filled, the missing part counts as silence (as for sub-blocks).
        const double nominalTick = static_cast<double> (subBlockLength) / kTicksPerBlock;
        ticks.fill (Tick { 0.0, nominalTick });
        tickPos = 0;
        recent.fill (0.0);
        recentPos = 0;
        completedSubBlocks = 0;
        current.momentary = current.shortTerm = kNoValue;
        resetProgramme();
    }

    /** Clears the programme measurements (integrated, range, max M/S) but keeps the momentary
        and short-term windows, which describe the most recent audio. */
    void resetProgramme() noexcept
    {
        std::fill (integratedHist.begin(), integratedHist.end(), Bin {});
        std::fill (rangeHist.begin(), rangeHist.end(), Bin {});
        integratedBins = rangeBins = UsedRange {};
        programmeSubBlocks = 0;
        current.integrated = current.range = kNoValue;
        current.momentaryMax = current.shortTermMax = kNoValue;
        // Maxima restart once a full window of post-reset audio has been measured.
    }

    /** Audio thread. Returns true if at least one tick (about 10 ms) completed (results changed). */
    bool process (const float* const* channelData, int numChannels, int numSamples) noexcept
    {
        const int n = std::min (numChannels, channels);
        if (channelData == nullptr || numSamples <= 0 || n <= 0)
            return false;

        bool updated = false;
        int offset = 0;
        while (offset < numSamples)
        {
            const auto remaining = static_cast<std::int64_t> (numSamples - offset);
            const int chunk = static_cast<int> (std::min (remaining, tickEnd (tickIndex) - subBlockCount));

            double energy = 0.0;
            for (int ch = 0; ch < n; ++ch)
            {
                const float g = channelWeight[static_cast<std::size_t> (ch)];
                if (channelData[ch] == nullptr || g == 0.0f)
                    continue;
                energy += static_cast<double> (g) * filterAndSquare (filterState[static_cast<std::size_t> (ch)], channelData[ch] + offset, chunk);
            }
            if (monoAsDualMono && n == 1)
                energy *= 2.0;

            subBlockEnergy += energy;
            tickEnergy += energy;
            subBlockCount += chunk;
            offset += chunk;

            if (subBlockCount == tickEnd (tickIndex))
            {
                const auto tickStart = tickIndex == 0 ? 0 : tickEnd (tickIndex - 1);
                ticks[static_cast<std::size_t> (tickPos)] = Tick { tickEnergy, static_cast<double> (subBlockCount - tickStart) };
                tickPos = (tickPos + 1) % kShortTermTicks;
                tickEnergy = 0.0;
                ++tickIndex;

                const bool subBlockDone = subBlockCount == subBlockLength;
                if (subBlockDone)
                {
                    completeSubBlock (subBlockEnergy / static_cast<double> (subBlockLength));
                    subBlockEnergy = 0.0;
                    subBlockCount = 0;
                    tickIndex = 0;
                }
                completeTick (subBlockDone);
                updated = true;
            }
        }
        return updated;
    }

    /** Treat a mono input as dual mono (+3.01 dB, as if played on two loudspeakers). */
    void setMonoAsDualMono (bool shouldBeDual) noexcept { monoAsDualMono = shouldBeDual; }

    const Results& getResults() const noexcept { return current; }

    /** Exact integrated loudness from the histogram (also used by tests). */
    float computeIntegrated() const noexcept
    {
        if (integratedBins.empty())
            return kNoValue;
        double sum = 0.0, count = 0.0;
        for (int b = integratedBins.lo; b <= integratedBins.hi; ++b)
        {
            sum += integratedHist[static_cast<std::size_t> (b)].energy;
            count += static_cast<double> (integratedHist[static_cast<std::size_t> (b)].count);
        }
        if (count <= 0.0)
            return kNoValue;

        const double relativeGate = energyToLufs (sum / count) - 10.0;
        double gatedSum = 0.0, gatedCount = 0.0;
        for (int b = std::max (integratedBins.lo, binIndexFor (relativeGate)); b <= integratedBins.hi; ++b)
        {
            const auto& bin = integratedHist[static_cast<std::size_t> (b)];
            if (bin.count == 0 || binCentre (b) <= relativeGate)
                continue;
            gatedSum += bin.energy;
            gatedCount += static_cast<double> (bin.count);
        }
        return gatedCount > 0.0 ? static_cast<float> (energyToLufs (gatedSum / gatedCount)) : kNoValue;
    }

    /** Loudness range (EBU Tech 3342) from the short-term histogram. */
    float computeRange() const noexcept
    {
        if (rangeBins.empty())
            return kNoValue;
        double power = 0.0, count = 0.0;
        for (int b = rangeBins.lo; b <= rangeBins.hi; ++b)
        {
            power += rangeHist[static_cast<std::size_t> (b)].energy;
            count += static_cast<double> (rangeHist[static_cast<std::size_t> (b)].count);
        }
        if (count <= 0.0)
            return kNoValue;

        const double relativeGate = 10.0 * std::log10 (power / count) - 20.0;
        std::uint64_t total = 0;
        const int first = std::max (rangeBins.lo, binIndexFor (relativeGate));
        for (int b = first; b <= rangeBins.hi; ++b)
            if (binCentre (b) > relativeGate)
                total += rangeHist[static_cast<std::size_t> (b)].count;
        if (total == 0)
            return kNoValue;

        auto percentile = [&] (double p)
        {
            const double target = p * static_cast<double> (total);
            double cumulative = 0.0;
            for (int b = first; b <= rangeBins.hi; ++b)
            {
                if (binCentre (b) <= relativeGate)
                    continue;
                cumulative += static_cast<double> (rangeHist[static_cast<std::size_t> (b)].count);
                if (cumulative >= target)
                    return binCentre (b);
            }
            return binCentre (rangeBins.hi);
        };
        return static_cast<float> (percentile (0.95) - percentile (0.10));
    }

private:
    struct FilterState { double s1 = 0, s2 = 0, h1 = 0, h2 = 0; };
    struct Tick { double energy = 0.0; double samples = 0.0; };
    struct Bin { double energy = 0.0; std::uint64_t count = 0; };
    struct UsedRange
    {
        int lo = kBins, hi = -1;
        bool empty() const noexcept { return hi < lo; }
        void include (int b) noexcept { lo = std::min (lo, b); hi = std::max (hi, b); }
    };

    static int binIndexFor (double lufs) noexcept
    {
        const double idx = std::floor ((lufs - kAbsoluteGate) / kBinWidth);
        return static_cast<int> (std::clamp (idx, 0.0, static_cast<double> (kBins - 1)));
    }
    static double binCentre (int b) noexcept { return kAbsoluteGate + (b + 0.5) * kBinWidth; }

    /** K-weights a run of samples (transposed direct form II, double) and returns the sum of squares. */
    double filterAndSquare (FilterState& st, const float* x, int count) const noexcept
    {
        const auto& f = filter;
        double s1 = st.s1, s2 = st.s2, h1 = st.h1, h2 = st.h2, sum = 0.0;
        for (int i = 0; i < count; ++i)
        {
            double in = static_cast<double> (x[i]);
            if (! std::isfinite (in))
                in = 0.0;
            const double y = f.shelfB[0] * in + s1;
            s1 = f.shelfB[1] * in - f.shelfA[1] * y + s2;
            s2 = f.shelfB[2] * in - f.shelfA[2] * y;
            const double z = f.hpB[0] * y + h1;
            h1 = f.hpB[1] * y - f.hpA[1] * z + h2;
            h2 = f.hpB[2] * y - f.hpA[2] * z;
            sum += z * z;
        }
        // Flush denormals in the state (silence after a signal)
        auto flush = [] (double v) { return std::abs (v) < 1.0e-30 ? 0.0 : v; };
        st.s1 = flush (s1); st.s2 = flush (s2); st.h1 = flush (h1); st.h2 = flush (h2);
        return sum;
    }

    /** End (in samples from the sub-block start) of tick t; the last one ends the sub-block. */
    std::int64_t tickEnd (int t) const noexcept
    {
        return (subBlockLength * (t + 1)) / kTicksPerBlock;
    }

    void completeTick (bool onSubBlockBoundary) noexcept
    {
        auto loudnessOfLast = [this] (int count)
        {
            double energy = 0.0, samples = 0.0;
            for (int i = 1; i <= count; ++i)
            {
                const auto& t = ticks[static_cast<std::size_t> ((tickPos - i + kShortTermTicks) % kShortTermTicks)];
                energy += t.energy;
                samples += t.samples;
            }
            return static_cast<float> (energyToLufs (samples > 0.0 ? energy / samples : 0.0));
        };

        current.momentary = loudnessOfLast (kMomentaryTicks);
        current.shortTerm = loudnessOfLast (kShortTermTicks);

        // Maxima: on the 100 ms grid, and only over windows entirely after the last programme reset.
        if (! onSubBlockBoundary)
            return;
        if (programmeSubBlocks >= kMomentaryBlocks && current.momentary > current.momentaryMax)
            current.momentaryMax = current.momentary;
        if (programmeSubBlocks >= kShortTermBlocks && current.shortTerm > current.shortTermMax)
            current.shortTermMax = current.shortTerm;
    }

    void completeSubBlock (double meanEnergy) noexcept
    {
        recent[static_cast<std::size_t> (recentPos)] = meanEnergy;
        recentPos = (recentPos + 1) % kShortTermBlocks;
        ++completedSubBlocks;
        ++programmeSubBlocks;

        auto meanOfLast = [this] (int count)
        {
            double sum = 0.0;
            for (int i = 1; i <= count; ++i)
                sum += recent[static_cast<std::size_t> ((recentPos - i + kShortTermBlocks) % kShortTermBlocks)];
            return sum / count;
        };

        // Gating and LRA use the sub-block windows (momentary / short-term themselves are
        // published per tick by completeTick(), which runs right after this).
        const double mEnergy = meanOfLast (kMomentaryBlocks);
        const double sEnergy = meanOfLast (kShortTermBlocks);

        // Gating block (400 ms, a new one every 100 ms) once 4 sub-blocks of this programme exist.
        if (programmeSubBlocks >= kMomentaryBlocks && completedSubBlocks >= kMomentaryBlocks)
        {
            const double l = energyToLufs (mEnergy);
            if (l > kAbsoluteGate)
            {
                const int b = binIndexFor (l);
                auto& bin = integratedHist[static_cast<std::size_t> (b)];
                bin.energy += mEnergy;
                ++bin.count;
                integratedBins.include (b);
            }
            current.integrated = computeIntegrated();
        }

        // LRA uses short-term values once the 3 s window holds 3 s of this programme.
        if (programmeSubBlocks >= kShortTermBlocks && completedSubBlocks >= kShortTermBlocks)
        {
            const double s = energyToLufs (sEnergy);
            if (s > kAbsoluteGate)
            {
                const int b = binIndexFor (s);
                auto& bin = rangeHist[static_cast<std::size_t> (b)];
                bin.energy += std::pow (10.0, s / 10.0);
                ++bin.count;
                rangeBins.include (b);
            }
            current.range = computeRange();
        }
    }

    double fs = 48000.0;
    int channels = 0;
    KWeighting filter;
    std::int64_t subBlockLength = 4800;
    std::int64_t subBlockCount = 0;
    double subBlockEnergy = 0.0;
    bool monoAsDualMono = false;
    std::array<float, maxChannels> channelWeight {};
    std::array<FilterState, maxChannels> filterState {};
    std::array<double, kShortTermBlocks> recent {};
    std::array<Tick, kShortTermTicks> ticks {};
    int tickPos = 0, tickIndex = 0;
    double tickEnergy = 0.0;
    int recentPos = 0;
    std::int64_t completedSubBlocks = 0;  // since resetAll (windows)
    std::int64_t programmeSubBlocks = 0;  // since resetProgramme (integrated / range)
    std::vector<Bin> integratedHist, rangeHist;
    UsedRange integratedBins, rangeBins;
    Results current;
};

} // namespace asx::meter::dsp
