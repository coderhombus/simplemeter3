#include "LoudnessMeter.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace asx::meter::dsp
{
using asx::dsp::energyToLufs;

void LoudnessMeter::UsedRange::include (int b) noexcept
{
    lo = std::min (lo, b);
    hi = std::max (hi, b);
}

int LoudnessMeter::binIndexFor (double lufs) noexcept
{
    const double idx = std::floor ((lufs - kAbsoluteGate) / kBinWidth);
    return static_cast<int> (std::clamp (idx, 0.0, static_cast<double> (kBins - 1)));
}

void LoudnessMeter::prepare (double sampleRate, int numChannels, const float* weights)
{
    fs = (sampleRate > 0.0 && std::isfinite (sampleRate)) ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 0, maxChannels);
    filter = asx::dsp::KWeighting::forSampleRate (fs);
    subBlockLength = std::max<std::int64_t> (kTicksPerBlock, std::llround (fs * 0.1));
    for (int ch = 0; ch < maxChannels; ++ch)
        channelWeight[static_cast<std::size_t> (ch)] = (weights != nullptr && ch < channels) ? std::max (0.0f, weights[ch]) : 1.0f;

    integratedHist.assign (static_cast<std::size_t> (kBins), Bin {});
    rangeHist.assign (static_cast<std::size_t> (kBins), Bin {});
    resetAll();
}

void LoudnessMeter::resetAll() noexcept
{
    for (auto& f : filterState)
        f = asx::dsp::KWeightingState {};
    subBlockEnergy = 0.0;
    subBlockCount = 0;
    tickEnergy = 0.0;
    tickIndex = 0;
    // Before the windows have filled, the missing part counts as silence (as for sub-blocks).
    window.reset (static_cast<double> (subBlockLength) / kTicksPerBlock);
    recent.fill (0.0);
    recentPos = 0;
    completedSubBlocks = 0;
    current.momentary = current.shortTerm = kNoValue;
    resetProgramme();
}

void LoudnessMeter::resetProgramme() noexcept
{
    std::fill (integratedHist.begin(), integratedHist.end(), Bin {});
    std::fill (rangeHist.begin(), rangeHist.end(), Bin {});
    integratedBins = rangeBins = UsedRange {};
    programmeSubBlocks = 0;
    current.integrated = current.range = kNoValue;
    current.momentaryMax = current.shortTermMax = kNoValue;
    // Maxima restart once a full window of post-reset audio has been measured.
}

bool LoudnessMeter::process (const float* const* channelData, int numChannels, int numSamples) noexcept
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
            energy += static_cast<double> (g) * filterState[static_cast<std::size_t> (ch)].sumOfSquares (filter, channelData[ch] + offset, chunk);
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
            window.push (tickEnergy, static_cast<double> (subBlockCount - tickStart));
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

float LoudnessMeter::computeIntegrated() const noexcept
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

float LoudnessMeter::computeRange() const noexcept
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

void LoudnessMeter::completeTick (bool onSubBlockBoundary) noexcept
{
    current.momentary = window.loudnessOfLast (kMomentaryTicks);
    current.shortTerm = window.loudnessOfLast (kShortTermTicks);

    // Maxima: on the 100 ms grid, and only over windows entirely after the last programme reset.
    if (! onSubBlockBoundary)
        return;
    if (programmeSubBlocks >= kMomentaryBlocks && current.momentary > current.momentaryMax)
        current.momentaryMax = current.momentary;
    if (programmeSubBlocks >= kShortTermBlocks && current.shortTerm > current.shortTermMax)
        current.shortTermMax = current.shortTerm;
}

void LoudnessMeter::completeSubBlock (double meanEnergy) noexcept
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
} // namespace asx::meter::dsp
