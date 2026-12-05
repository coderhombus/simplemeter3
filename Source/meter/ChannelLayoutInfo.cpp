#include "ChannelLayoutInfo.h"

#include <algorithm>

namespace asx::meter
{
float loudnessWeight (juce::AudioChannelSet::ChannelType type) noexcept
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

ChannelLayoutInfo describeLayout (const juce::AudioChannelSet& set)
{
    ChannelLayoutInfo info;
    info.numChannels = std::min (set.size(), kMaxChannels);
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
} // namespace asx::meter
