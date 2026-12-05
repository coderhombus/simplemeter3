#pragma once

#include <JuceHeader.h>

namespace asx::fw
{
/** What a feature is prepared for (message thread, from prepareToPlay). */
struct ProcessSpec
{
    double sampleRate = 44100.0;
    int maximumBlockSize = 512; ///< blocks passed to process() never exceed this
    int numChannels = 2;
};

/**
    One block of audio on its way through the FeatureChain.

    `audio` is processed in place. `dry` is the chain's input for the same samples, delayed by
    the chain's total latency so it lines up with `audio` (for dry/wet, delta, bypass). Both
    are views (no ownership, no allocation) of at most ProcessSpec::maximumBlockSize samples.
*/
struct ProcessContext
{
    juce::dsp::AudioBlock<float> audio;
    juce::dsp::AudioBlock<const float> dry;
};

/**
    A unit of processing in the plugin's chain (gain, filter, mix stage, ...).

    A feature declares its parameters as fw::params specs (the app lists them, because the
    APVTS is built before any feature can be asked), then:
    - bind(): once, after the APVTS exists (message thread): cache ParameterRefs.
    - prepare(): message thread, from prepareToPlay; may allocate.
    - process(): audio thread; no locks, no allocation.
    - latencySamples(): constant between prepare() calls; the chain reports the sum to the host.

    Features are owned by the processor (members) and registered with a FeatureChain, which
    only holds references.
*/
class Feature
{
public:
    virtual ~Feature() = default;

    virtual void bind (juce::AudioProcessorValueTreeState&) {}
    virtual void prepare (const ProcessSpec&) = 0;
    virtual void process (ProcessContext&) noexcept = 0;
    virtual void reset() noexcept {}
    virtual int latencySamples() const noexcept { return 0; }
};
} // namespace asx::fw
