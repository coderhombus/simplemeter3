#pragma once

#include <JuceHeader.h>

#include "framework/processing/Feature.h"

#include <vector>

namespace asx::fw
{
/**
    Runs features in a fixed order, the order they were added in. A chain is itself a Feature,
    so chains nest: a plugin's own processing can be one chain placed inside another (e.g. in
    the channel strip's insert slot).

    Used at the top (process (buffer, numChannels)), it also keeps a copy of its input, delayed
    by its total latency + alignment, and gives it to every feature as ProcessContext::dry, so
    mix-type features (dry/wet, delta, bypass) line up with the processed signal. The dry copy
    is aligned with the END of the chain: a feature using it must come after every feature
    that delays the signal. Blocks longer than the prepared maximum are processed in pieces.
    Nested (process (ProcessContext&)), it passes the outer context through to its features.

    Threads: add() during construction; bind() once the parameters exist; prepare() on the
    message thread; process() and reset() on the audio thread (no allocation).
    latencySamples() / alignmentSamples() are valid after prepare().
*/
class FeatureChain final : public Feature
{
public:
    void add (Feature& feature);

    // Feature
    void bind (juce::AudioProcessorValueTreeState& parameters) override;
    void prepare (const ProcessSpec& spec) override;
    void process (ProcessContext& context) noexcept override;
    void reset() noexcept override;
    int latencySamples() const noexcept override { return latency; }
    int alignmentSamples() const noexcept override { return alignment; }

    /** Audio thread, top-level use: processes the buffer in place (see class comment). */
    void process (juce::AudioBuffer<float>& buffer, int numChannels) noexcept;

    /** Audio thread: outputs the input delayed by the chain's reported latency, without running
        any feature (the host's bypass: the plugin is off, but its timing stays the same). */
    void processBypassed (juce::AudioBuffer<float>& buffer, int numChannels) noexcept;
private:
    void captureDry (const juce::dsp::AudioBlock<float>& input) noexcept;

    std::vector<Feature*> features;
    ProcessSpec prepared;
    int latency = 0, alignment = 0;

    juce::AudioBuffer<float> dryBuffer;   // one block of the delayed input
    juce::AudioBuffer<float> dryDelay;    // latency samples per channel (circular)
    int dryDelayPosition = 0;
};
} // namespace asx::fw
