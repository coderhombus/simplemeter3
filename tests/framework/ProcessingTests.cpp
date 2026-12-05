// fw::FeatureChain and the reference features (gain, bypass).

#include "framework/TestHarness.h"
#include "framework/AllocationCounter.h"

#include <JuceHeader.h>

#include "features/bypass/BypassFeature.h"
#include "features/gain/GainFeature.h"
#include "framework/params/ParameterSpec.h"
#include "framework/processing/FeatureChain.h"

#include <array>
#include <cmath>
#include <vector>

namespace
{
using asx::fw::Feature;
using asx::fw::FeatureChain;
using asx::fw::ProcessContext;
using asx::fw::ProcessSpec;

/** Records its position in the chain and the block sizes it saw; adds `offset` to the audio. */
struct Recorder final : Feature
{
    Recorder (std::vector<int>& orderToUse, int idToUse, float offsetToUse) : order (orderToUse), id (idToUse), offset (offsetToUse) {}
    void prepare (const ProcessSpec& spec) override { maxBlock = spec.maximumBlockSize; }
    void process (ProcessContext& c) noexcept override
    {
        if (order.size() < order.capacity())
            order.push_back (id);
        largestBlock = std::max (largestBlock, static_cast<int> (c.audio.getNumSamples()));
        c.audio.add (offset);
    }
    std::vector<int>& order;
    int id;
    float offset;
    int maxBlock = 0, largestBlock = 0;
};

/** A pure delay of `samples`, reporting it as latency. */
struct Delay final : Feature
{
    explicit Delay (int samplesToUse) : samples (samplesToUse) {}
    void prepare (const ProcessSpec& spec) override { line.assign (static_cast<size_t> (spec.numChannels * samples), 0.0f); position = 0; }
    void process (ProcessContext& c) noexcept override
    {
        const int start = position;
        for (size_t ch = 0; ch < c.audio.getNumChannels(); ++ch)
        {
            position = start;
            float* x = c.audio.getChannelPointer (ch);
            for (size_t i = 0; i < c.audio.getNumSamples(); ++i)
            {
                float& slot = line[ch * static_cast<size_t> (samples) + static_cast<size_t> (position)];
                std::swap (slot, x[i]);
                position = (position + 1) % samples;
            }
        }
    }
    int latencySamples() const noexcept override { return samples; }
    int samples;
    std::vector<float> line;
    int position = 0;
};

/** Checks that the dry signal it is given equals the (already delayed) audio. */
struct DryChecker final : Feature
{
    void prepare (const ProcessSpec&) override {}
    void process (ProcessContext& c) noexcept override
    {
        for (size_t ch = 0; ch < c.audio.getNumChannels(); ++ch)
            for (size_t i = 0; i < c.audio.getNumSamples(); ++i)
                maxError = std::max (maxError, std::abs (c.audio.getChannelPointer (ch)[i] - c.dry.getChannelPointer (ch)[i]));
    }
    float maxError = 0.0f;
};

void ramp (juce::AudioBuffer<float>& b, int& n)
{
    for (int i = 0; i < b.getNumSamples(); ++i, ++n)
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            b.setSample (ch, i, static_cast<float> (n % 1000) * 0.001f + static_cast<float> (ch));
}

/** A processor holding an APVTS with the reference features' parameters. */
struct FeatureHost final : juce::AudioProcessor
{
    FeatureHost()
        : state (*this, nullptr, "Parameters",
                 asx::fw::params::LayoutBuilder()
                     .add (asx::features::gainSpecs::inputGain())
                     .add (asx::features::gainSpecs::outputGain())
                     .add (asx::features::bypassSpecs::pluginBypass())
                     .build())
    {
    }
    const juce::String getName() const override { return "FeatureHost"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    void set (const char* id, float plainValue)
    {
        auto* p = state.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
    }

    juce::AudioProcessorValueTreeState state;
};
} // namespace

TEST_CASE ("FeatureChain: runs features in order, in blocks no larger than prepared")
{
    std::vector<int> order;
    order.reserve (64);
    Recorder a (order, 1, 1.0f), b (order, 2, 10.0f), c (order, 3, 100.0f);
    FeatureChain chain;
    chain.add (a);
    chain.add (b);
    chain.add (c);
    chain.prepare ({ 48000.0, 64, 2 });

    juce::AudioBuffer<float> buffer (2, 200); // larger than prepared: processed in pieces
    buffer.clear();
    chain.process (buffer, 2);
    CHECK ((order == std::vector<int> { 1, 2, 3, 1, 2, 3, 1, 2, 3, 1, 2, 3 })); // 64 + 64 + 64 + 8
    CHECK (a.largestBlock == 64);
    CHECK (buffer.getSample (1, 199) == 111.0f); // every sample went through all three
    CHECK (chain.latencySamples() == 0);
}

TEST_CASE ("FeatureChain: the dry signal lines up with a latent chain")
{
    for (const int block : { 32, 256 })
    {
        Delay delay (100);
        DryChecker checker;
        FeatureChain chain;
        chain.add (delay);
        chain.add (checker);
        chain.prepare ({ 48000.0, block, 2 });
        CHECK (chain.latencySamples() == 100);

        juce::AudioBuffer<float> buffer (2, 333);
        int n = 0;
        for (int i = 0; i < 20; ++i)
        {
            ramp (buffer, n);
            chain.process (buffer, 2);
        }
        CHECK (checker.maxError == 0.0f);
    }
}

TEST_CASE ("Features: gain is smoothed and exact; bypass crossfades to the dry input")
{
    FeatureHost host;
    asx::features::GainFeature gain (asx::features::gainSpecs::inputGain());
    asx::features::BypassFeature bypass;
    FeatureChain chain;
    chain.add (gain);
    chain.add (bypass);
    chain.bind (host.state);
    chain.prepare ({ 48000.0, 512, 2 });

    juce::AudioBuffer<float> buffer (2, 512);
    auto fill = [&] { for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i) buffer.setSample (ch, i, 0.5f); };

    // 0 dB: untouched, bit for bit.
    fill();
    chain.process (buffer, 2);
    CHECK (buffer.getSample (0, 100) == 0.5f);

    // -6 dB: ramps over 20 ms, then exact.
    host.set ("inputGain", -6.0f);
    fill();
    chain.process (buffer, 2);
    CHECK (buffer.getSample (0, 0) > 0.49f);  // starts near the old gain (no jump)
    for (int i = 0; i < 4; ++i) { fill(); chain.process (buffer, 2); }
    CHECK_NEAR (buffer.getSample (1, 511), 0.5 * std::pow (10.0, -6.0 / 20.0), 1.0e-6);

    // Plugin bypass: crossfades (10 ms) to the dry input, then outputs it exactly.
    host.set ("pluginBypass", 1.0f);
    fill();
    chain.process (buffer, 2);
    CHECK (buffer.getSample (0, 0) < 0.3f); // still (mostly) processed at the start of the fade
    fill();
    chain.process (buffer, 2);
    CHECK (buffer.getSample (0, 511) == 0.5f);
}

TEST_CASE ("Features: processing allocates nothing, also while parameters move")
{
    FeatureHost host;
    asx::features::GainFeature in (asx::features::gainSpecs::inputGain()), out (asx::features::gainSpecs::outputGain());
    asx::features::BypassFeature bypass;
    FeatureChain chain;
    chain.add (in);
    chain.add (out);
    chain.add (bypass);
    chain.bind (host.state);
    chain.prepare ({ 96000.0, 256, 8 });

    juce::AudioBuffer<float> buffer (8, 700); // > prepared size: chunked
    int n = 0;
    long allocations = 0;
    for (int i = 0; i < 100; ++i)
    {
        if (i % 10 == 0)
        {
            host.set ("inputGain", static_cast<float> (i % 24 - 12));
            host.set ("pluginBypass", (i / 10) % 2 == 0 ? 1.0f : 0.0f);
        }
        ramp (buffer, n);
        const asx::test::ScopedAllocationCount count;
        chain.process (buffer, 8);
        allocations += count.count();
    }
    CHECK (allocations == 0);
}
