#pragma once

#include <JuceHeader.h>

#include "framework/processing/Feature.h"

#include <vector>

namespace asx::fw
{
/**
    Runs the plugin's features in a fixed order, the order they were added in.

    It keeps a copy of the chain's input, delayed by the chain's total latency, and gives it to
    every feature as ProcessContext::dry, so mix-type features (dry/wet, delta, bypass) line up
    with the processed signal. Blocks longer than the prepared maximum are processed in pieces.

    Threads: add()/bind() during construction; prepare() on the message thread; process() and
    reset() on the audio thread (no allocation). latencySamples() is valid after prepare().
*/
class FeatureChain
{
public:
    void add (Feature& feature);
    void bind (juce::AudioProcessorValueTreeState& parameters);

    void prepare (const ProcessSpec& spec);
    void process (juce::AudioBuffer<float>& buffer, int numChannels) noexcept;

    /** Audio thread: outputs the input delayed by the chain's latency, without running any
        feature (the host's bypass: the plugin is off, but its timing stays the same). */
    void processBypassed (juce::AudioBuffer<float>& buffer, int numChannels) noexcept;
    void reset() noexcept;

    int latencySamples() const noexcept { return latency; }

private:
    void captureDry (const juce::dsp::AudioBlock<float>& input) noexcept;

    std::vector<Feature*> features;
    ProcessSpec prepared;
    int latency = 0;

    juce::AudioBuffer<float> dryBuffer;   // one block of the delayed input
    juce::AudioBuffer<float> dryDelay;    // latency samples per channel (circular)
    int dryDelayPosition = 0;
};
} // namespace asx::fw
