#include "MeterSection.h"

#include "meter/MeterSettings.h"

#include <algorithm>

namespace asx::meter
{
void MeterSection::prepare (double sampleRate, const juce::AudioChannelSet& layout, int numInputChannels, int numOutputChannels)
{
    const auto info = describeLayout (layout);

    engines[input].prepare (sampleRate, numInputChannels, info.loudnessWeights.data());
    engines[output].prepare (sampleRate, numOutputChannels, info.loudnessWeights.data());

    {
        const std::scoped_lock lock (layoutMutex);
        layoutInfo = info;
    }
    layoutGeneration.fetch_add (1, std::memory_order_release);
    wasPlaying = false;
}

ChannelLayoutInfo MeterSection::getLayoutInfo() const
{
    const std::scoped_lock lock (layoutMutex);
    return layoutInfo;
}

void MeterSection::handleTransport (juce::AudioPlayHead* playHead) noexcept
{
    bool playing = false;
    if (playHead != nullptr)
        if (const auto position = playHead->getPosition())
            playing = position->getIsPlaying();

    if (playing && ! wasPlaying)
    {
        const bool holds = resetHoldsOnPlayback.load (std::memory_order_relaxed);
        const bool programme = resetLoudnessOnPlayback.load (std::memory_order_relaxed);
        for (auto& engine : engines)
        {
            if (holds)
                engine.resetHolds();
            if (programme)
                engine.resetLoudnessProgramme();
        }
    }
    wasPlaying = playing;
}

void MeterSection::processInput (const juce::AudioBuffer<float>& buffer, int numChannels) noexcept
{
    engines[input].process (buffer.getArrayOfReadPointers(), std::min (numChannels, buffer.getNumChannels()), buffer.getNumSamples());
}

void MeterSection::processOutput (const juce::AudioBuffer<float>& buffer, int numChannels) noexcept
{
    engines[output].process (buffer.getArrayOfReadPointers(), std::min (numChannels, buffer.getNumChannels()), buffer.getNumSamples());
}

void MeterSection::applySettings (const MeterSettings& s) noexcept
{
    for (auto& engine : engines)
    {
        auto& level = engine.getLevel();
        level.setWindowMs (s.rmsWindowMs);
        level.setMode (s.rmsMode);
        level.setHistory (s.rmsHistory);
        engine.setMonoAsDualMono (s.monoAsDualMono);
    }
    engines[input].setTruePeakEnabled (s.truePeakInput);
    engines[output].setTruePeakEnabled (s.truePeakOutput);
    engines[input].setLoudnessEnabled (s.loudnessInput);
    engines[output].setLoudnessEnabled (s.loudnessOutput);
    resetHoldsOnPlayback.store (s.resetHoldsOnPlayback, std::memory_order_relaxed);
    resetLoudnessOnPlayback.store (s.resetLoudnessOnPlayback, std::memory_order_relaxed);
}

void MeterSection::requestLoudnessReset() noexcept
{
    for (auto& engine : engines)
        engine.requestLoudnessReset();
}

bool MeterSection::isLoudnessActive() const noexcept
{
    return engines[input].isLoudnessActive() || engines[output].isLoudnessActive();
}
} // namespace asx::meter
