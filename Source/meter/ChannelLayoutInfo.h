#pragma once

#include <JuceHeader.h>

#include "meter/MeterConfig.h"

#include <array>

namespace asx::meter
{

/** What the meters need to know about the bus layout: per-channel loudness weights and
    short display names. Fixed size, so it can be copied without allocation.
    A value type: built on the message thread by describeLayout() (MeterSection::prepare),
    copied to the editor through MeterSection::getLayoutInfo(). */
struct ChannelLayoutInfo
{
    int numChannels = 0;
    std::array<float, kMaxChannels> loudnessWeights {};
    std::array<std::array<char, 8>, kMaxChannels> names {};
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
float loudnessWeight (juce::AudioChannelSet::ChannelType type) noexcept;

/** Names (abbreviated channel types; numbers for discrete layouts; "M" for mono) and
    loudness weights for a bus layout. Channels beyond kMaxChannels are ignored. */
ChannelLayoutInfo describeLayout (const juce::AudioChannelSet& set);

} // namespace asx::meter
