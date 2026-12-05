#pragma once

#include <JuceHeader.h>

#include "framework/params/ParameterRef.h"
#include "framework/params/ParameterSpec.h"
#include "framework/processing/Feature.h"

namespace asx::features
{
/** Parameter specs for the gain stages. IDs are permanent once released. */
namespace gainSpecs
{
    const fw::params::FloatSpec& inputGain();
    const fw::params::FloatSpec& outputGain();
} // namespace gainSpecs

/**
    A gain stage: one dB parameter, smoothed (20 ms) to avoid zipper noise. The same class is
    used for input and output gain, each with its own spec. Costs nothing at 0 dB.

    Threads and lifetime: as fw::Feature (bind/prepare: message thread; process: audio
    thread, reading the parameter lock-free). Owned by features::ChannelStrip.
*/
class GainFeature final : public fw::Feature
{
public:
    explicit GainFeature (const fw::params::FloatSpec& spec) : gainSpec (spec) {}

    void bind (juce::AudioProcessorValueTreeState& parameters) override { gain.bind (parameters, gainSpec); }
    void prepare (const fw::ProcessSpec& spec) override;
    void process (fw::ProcessContext& context) noexcept override;
    void reset() noexcept override { smoothed.setCurrentAndTargetValue (gain.processed()); }

private:
    const fw::params::FloatSpec& gainSpec;
    fw::params::FloatRef gain;
    juce::SmoothedValue<float> smoothed { 1.0f };
};
} // namespace asx::features
