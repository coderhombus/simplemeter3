#include "ChannelStrip.h"

#include "features/bypass/BypassFeature.h"
#include "features/gain/GainFeature.h"
#include "framework/processing/FeatureChain.h"

namespace asx::features
{
struct ChannelStrip::Impl
{
    explicit Impl (fw::Feature& core)
    {
        chain.add (inputGain);   // input section
        chain.add (core);        // insert slot: the plugin's own processing
                                 // output section, mix stage: later
        chain.add (outputGain);
        chain.add (pluginBypass); // last: the dry signal is the strip's input, aligned with the end
    }

    GainFeature inputGain { gainSpecs::inputGain() };
    GainFeature outputGain { gainSpecs::outputGain() };
    BypassFeature pluginBypass;
    fw::FeatureChain chain;
};

ChannelStrip::ChannelStrip (fw::Feature& core) : impl (std::make_unique<Impl> (core)) {}
ChannelStrip::~ChannelStrip() = default;

void ChannelStrip::bind (juce::AudioProcessorValueTreeState& parameters) { impl->chain.bind (parameters); }
void ChannelStrip::prepare (const fw::ProcessSpec& spec) { impl->chain.prepare (spec); }
void ChannelStrip::process (juce::AudioBuffer<float>& buffer, int numChannels) noexcept { impl->chain.process (buffer, numChannels); }
void ChannelStrip::processBypassed (juce::AudioBuffer<float>& buffer, int numChannels) noexcept { impl->chain.processBypassed (buffer, numChannels); }
void ChannelStrip::reset() noexcept { impl->chain.reset(); }
int ChannelStrip::latencySamples() const noexcept { return impl->chain.latencySamples(); }
} // namespace asx::features
