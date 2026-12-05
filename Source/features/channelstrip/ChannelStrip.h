#pragma once

#include <JuceHeader.h>

#include <memory>

namespace asx::fw
{
class Feature;
struct ProcessSpec;
} // namespace asx::fw

namespace asx::features
{
/**
    The channel strip: the processing every plugin built from the template shares, around an
    insert slot for the plugin's own processing.

        input -> input section -> [insert slot: the plugin's core] -> output section
              -> mix stage -> output gain -> Plugin Bypass -> output

    Today the input section is input gain; the output section and the mix stage are empty;
    later: polarity and high-pass (input section), width/pan and sample delay (output
    section), dry/wet, delta and loudness match (mix stage).

    The dry signal is the strip's input (decision S6), delayed to line up with the output, so
    Plugin Bypass returns exactly the input. The strip asks the core for its latency and
    alignment like any other feature, so the latency reported to the host and the dry
    alignment include the plugin's own processing.

    The strip's features are private (pimpl): users include this header only. Parameters:
    channelStripParameters (ChannelStripParameters.h). UI: ChannelStripUi.

    Threads and lifetime: as fw::FeatureChain. `core` is referenced and must outlive the strip.
*/
class ChannelStrip
{
public:
    explicit ChannelStrip (fw::Feature& core);
    ~ChannelStrip();

    void bind (juce::AudioProcessorValueTreeState& parameters);
    void prepare (const fw::ProcessSpec& spec);
    void process (juce::AudioBuffer<float>& buffer, int numChannels) noexcept;
    /** The host's bypass: input through, delayed by latencySamples(); nothing runs. */
    void processBypassed (juce::AudioBuffer<float>& buffer, int numChannels) noexcept;
    void reset() noexcept;

    /** Latency to report to the host (valid after prepare()). */
    int latencySamples() const noexcept;

    ChannelStrip (const ChannelStrip&) = delete;
    ChannelStrip& operator= (const ChannelStrip&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace asx::features
