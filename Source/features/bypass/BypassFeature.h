#pragma once

#include <JuceHeader.h>

#include "framework/params/ParameterRef.h"
#include "framework/params/ParameterSpec.h"
#include "framework/processing/Feature.h"

namespace asx::features
{
namespace bypassSpecs
{
    /** "Plugin Bypass": the plugin's own bypass, separate from the host's. */
    const fw::params::BoolSpec& pluginBypass();
} // namespace bypassSpecs

/**
    The plugin's own bypass: crossfades (10 ms) between the processed signal and the chain's
    dry input (latency-aligned, see FeatureChain). Separate from the host's bypass, which
    switches the whole plugin off; this one keeps the plugin running (meters, latency), and is
    the place for comparison features such as gain matching. Put it last in the chain.

    Threads and lifetime: as fw::Feature (bind/prepare: message thread; process: audio
    thread). Owned by features::ChannelStrip.
*/
class BypassFeature final : public fw::Feature
{
public:
    void bind (juce::AudioProcessorValueTreeState& parameters) override { bypass.bind (parameters, bypassSpecs::pluginBypass()); }
    void prepare (const fw::ProcessSpec& spec) override;
    void process (fw::ProcessContext& context) noexcept override;
    void reset() noexcept override { dryAmount.setCurrentAndTargetValue (bypass.get() ? 1.0f : 0.0f); }

private:
    fw::params::BoolRef bypass;
    juce::SmoothedValue<float> dryAmount { 0.0f }; // 0 = processed, 1 = dry
};
} // namespace asx::features
