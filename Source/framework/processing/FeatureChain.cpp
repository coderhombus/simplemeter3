#include "FeatureChain.h"

#include <algorithm>

namespace asx::fw
{
void FeatureChain::add (Feature& feature)
{
    features.push_back (&feature);
}

void FeatureChain::bind (juce::AudioProcessorValueTreeState& parameters)
{
    for (auto* f : features)
        f->bind (parameters);
}

void FeatureChain::prepare (const ProcessSpec& spec)
{
    prepared = spec;
    prepared.maximumBlockSize = std::max (1, spec.maximumBlockSize);

    latency = 0;
    for (auto* f : features)
    {
        f->prepare (prepared);
        latency += f->latencySamples();
    }

    dryBuffer.setSize (std::max (1, spec.numChannels), prepared.maximumBlockSize);
    dryDelay.setSize (std::max (1, spec.numChannels), std::max (1, latency));
    dryDelay.clear();
    dryDelayPosition = 0;
}

void FeatureChain::reset() noexcept
{
    for (auto* f : features)
        f->reset();
    dryDelay.clear();
    dryDelayPosition = 0;
}

void FeatureChain::captureDry (const juce::dsp::AudioBlock<float>& input) noexcept
{
    const auto numChannels = static_cast<int> (input.getNumChannels());
    const auto numSamples = static_cast<int> (input.getNumSamples());

    if (latency == 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            dryBuffer.copyFrom (ch, 0, input.getChannelPointer (static_cast<size_t> (ch)), numSamples);
        return;
    }

    // Delay by the chain's latency: read the oldest sample, write the newest.
    int position = dryDelayPosition;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* in = input.getChannelPointer (static_cast<size_t> (ch));
        float* out = dryBuffer.getWritePointer (ch);
        float* line = dryDelay.getWritePointer (ch);
        position = dryDelayPosition;
        for (int i = 0; i < numSamples; ++i)
        {
            out[i] = line[position];
            line[position] = in[i];
            if (++position == latency)
                position = 0;
        }
    }
    dryDelayPosition = position;
}

void FeatureChain::processBypassed (juce::AudioBuffer<float>& buffer, int numChannels) noexcept
{
    numChannels = std::min ({ numChannels, buffer.getNumChannels(), dryBuffer.getNumChannels() });
    if (numChannels <= 0)
        return;

    const juce::dsp::AudioBlock<float> whole (buffer.getArrayOfWritePointers(), static_cast<size_t> (numChannels),
                                              static_cast<size_t> (buffer.getNumSamples()));
    for (size_t start = 0; start < whole.getNumSamples(); start += static_cast<size_t> (prepared.maximumBlockSize))
    {
        const auto length = std::min (static_cast<size_t> (prepared.maximumBlockSize), whole.getNumSamples() - start);
        auto audio = whole.getSubBlock (start, length);
        captureDry (audio);
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            juce::FloatVectorOperations::copy (audio.getChannelPointer (ch), dryBuffer.getReadPointer (static_cast<int> (ch)), static_cast<int> (length));
    }
}

void FeatureChain::process (juce::AudioBuffer<float>& buffer, int numChannels) noexcept
{
    numChannels = std::min ({ numChannels, buffer.getNumChannels(), dryBuffer.getNumChannels() });
    if (numChannels <= 0 || features.empty())
        return;

    const juce::dsp::AudioBlock<float> whole (buffer.getArrayOfWritePointers(), static_cast<size_t> (numChannels),
                                              static_cast<size_t> (buffer.getNumSamples()));
    const juce::dsp::AudioBlock<float> dryWhole (dryBuffer.getArrayOfWritePointers(), static_cast<size_t> (numChannels),
                                                 static_cast<size_t> (dryBuffer.getNumSamples()));

    for (size_t start = 0; start < whole.getNumSamples(); start += static_cast<size_t> (prepared.maximumBlockSize))
    {
        const auto length = std::min (static_cast<size_t> (prepared.maximumBlockSize), whole.getNumSamples() - start);
        auto audio = whole.getSubBlock (start, length);
        captureDry (audio);

        ProcessContext context { audio, juce::dsp::AudioBlock<const float> (dryWhole.getSubBlock (0, length)) };
        for (auto* f : features)
            f->process (context);
    }
}
} // namespace asx::fw
