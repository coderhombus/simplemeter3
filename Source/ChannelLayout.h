#pragma once

#include <JuceHeader.h>

#include "PluginConfig.h"

#include <array>
#include <cstdio>

namespace sm3
{

/** What the meters need to know about the bus layout: per-channel loudness weights and
    short display names. Fixed size, so it can be copied without allocation. */
struct ChannelLayoutInfo
{
    int numChannels = 0;
    std::array<float, config::kMaxChannels> loudnessWeights {};
    std::array<std::array<char, 8>, config::kMaxChannels> names {};
    bool isAmbisonic = false;
};

/**
    Loudness channel weight Gi per ITU-R BS.1770-5 (Annex 1 / Annex 3): 1.41 (+1.5 dB) for
    loudspeakers below 30 degrees elevation at 60-120 degrees azimuth (side and side-rear
    surrounds, wides), 0 for LFE channels (excluded), 1.0 for everything else (front, centre,
    rear beyond 120 degrees, height and bottom layers, discrete/unknown channels).

    Ambisonic layouts are not covered by BS.1770: only W (ACN 0, the omnidirectional pressure
    component) is measured, as an approximation.
*/
inline float loudnessWeight (juce::AudioChannelSet::ChannelType type) noexcept
{
    using T = juce::AudioChannelSet;
    switch (type)
    {
        case T::LFE:
        case T::LFE2:
            return 0.0f;

        case T::leftSurround:      // 5.x surrounds, +-110 degrees
        case T::rightSurround:
        case T::leftSurroundSide:  // 7.x sides, +-90 degrees
        case T::rightSurroundSide:
        case T::wideLeft:          // +-60 degrees
        case T::wideRight:
            return 1.41f;

        default:
            break;
    }

    return 1.0f;
}

inline ChannelLayoutInfo describeLayout (const juce::AudioChannelSet& set)
{
    ChannelLayoutInfo info;
    info.numChannels = std::min (set.size(), config::kMaxChannels);
    info.isAmbisonic = set.getAmbisonicOrder() >= 0;

    for (int ch = 0; ch < info.numChannels; ++ch)
    {
        const auto type = set.getTypeOfChannel (ch);
        info.loudnessWeights[static_cast<size_t> (ch)] = info.isAmbisonic ? (ch == 0 ? 1.0f : 0.0f) // W only
                                                                          : loudnessWeight (type);

        juce::String name = juce::AudioChannelSet::getAbbreviatedChannelTypeName (type);
        if (set.isDiscreteLayout() || name.isEmpty())
            name = juce::String (ch + 1);
        if (set.size() == 1)
            name = "M";
        name.copyToUTF8 (info.names[static_cast<size_t> (ch)].data(), info.names[static_cast<size_t> (ch)].size());
    }
    return info;
}

} // namespace sm3
