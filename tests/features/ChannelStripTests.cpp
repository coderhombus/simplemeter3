// features::ChannelStrip: the insert slot, latency/alignment, Plugin Bypass and Host Bypass.

#include "framework/TestHarness.h"
#include "framework/AllocationCounter.h"

#include <JuceHeader.h>

#include "features/channelstrip/ChannelStrip.h"
#include "features/channelstrip/ChannelStripParameters.h"
#include "framework/params/ParameterSpec.h"
#include "framework/processing/FeatureChain.h"

#include <cmath>
#include <vector>

namespace
{
using asx::features::ChannelStrip;
using asx::fw::Feature;
using asx::fw::FeatureChain;
using asx::fw::ProcessContext;
using asx::fw::ProcessSpec;
namespace ids = asx::features::channelStripParameters;

/** Remembers the last sample it saw; optionally scales the audio. */
struct Probe final : Feature
{
    void prepare (const ProcessSpec&) override {}
    void process (ProcessContext& c) noexcept override
    {
        last = c.audio.getSample (0, static_cast<int> (c.audio.getNumSamples()) - 1);
        c.audio.multiplyBy (scale);
    }
    float last = 0.0f, scale = 1.0f;
};

/** A pure delay, reported as latency or (deliberate delay) as alignment. */
struct Delay final : Feature
{
    Delay (int samplesToUse, bool asAlignment) : samples (samplesToUse), alignment (asAlignment) {}
    void prepare (const ProcessSpec& spec) override
    {
        line.assign (static_cast<size_t> (spec.numChannels * samples), 0.0f);
        position = 0;
    }
    void process (ProcessContext& c) noexcept override
    {
        const int start = position;
        for (size_t ch = 0; ch < c.audio.getNumChannels(); ++ch)
        {
            position = start;
            float* x = c.audio.getChannelPointer (ch);
            for (size_t i = 0; i < c.audio.getNumSamples(); ++i)
            {
                std::swap (line[ch * static_cast<size_t> (samples) + static_cast<size_t> (position)], x[i]);
                position = (position + 1) % samples;
            }
        }
    }
    int latencySamples() const noexcept override { return alignment ? 0 : samples; }
    int alignmentSamples() const noexcept override { return alignment ? samples : 0; }
    int samples;
    bool alignment;
    std::vector<float> line;
    int position = 0;
};

/** A processor holding an APVTS with the strip's parameters. */
struct StripHost final : juce::AudioProcessor
{
    StripHost() : state (*this, nullptr, "Parameters", asx::fw::params::LayoutBuilder().add (ids::specs()).build()) {}
    const juce::String getName() const override { return "StripHost"; }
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

/** Input sample n of channel ch: distinct per sample and channel, never zero. */
float input (int n, int ch) { return 0.001f * static_cast<float> (n % 997 + 1) + static_cast<float> (ch); }

void fillRamp (juce::AudioBuffer<float>& b, int& n)
{
    for (int i = 0; i < b.getNumSamples(); ++i, ++n)
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            b.setSample (ch, i, input (n, ch));
}

/** Largest difference between the output (samples starting at stream position `start`) and the input delayed by `delay`. */
float errorAgainstDelayedInput (const juce::AudioBuffer<float>& b, int start, int delay)
{
    float error = 0.0f;
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            const int n = start + i - delay;
            const float expected = n < 0 ? 0.0f : input (n, ch);
            error = std::max (error, std::abs (b.getSample (ch, i) - expected));
        }
    return error;
}

void fill (juce::AudioBuffer<float>& b, float value)
{
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        juce::FloatVectorOperations::fill (b.getWritePointer (ch), value, b.getNumSamples());
}
} // namespace

TEST_CASE ("ChannelStrip: the ID constants name its specs, in host order")
{
    const auto specs = ids::specs();
    REQUIRE (specs.size() == 3);
    CHECK (juce::String (asx::fw::params::idOf (specs[0])) == ids::inputGain);
    CHECK (juce::String (asx::fw::params::idOf (specs[1])) == ids::outputGain);
    CHECK (juce::String (asx::fw::params::idOf (specs[2])) == ids::pluginBypass);
}

TEST_CASE ("ChannelStrip: the insert slot runs after input gain and before output gain")
{
    StripHost host;
    Probe probe;
    FeatureChain core;
    core.add (probe);
    ChannelStrip strip (core);
    strip.bind (host.state);
    strip.prepare ({ 48000.0, 512, 2 });

    host.set (ids::inputGain, 12.0f);
    host.set (ids::outputGain, -6.0f);
    juce::AudioBuffer<float> buffer (2, 512);
    for (int i = 0; i < 10; ++i) // past the gain smoothing
    {
        fill (buffer, 0.25f);
        strip.process (buffer, 2);
    }
    const double in = std::pow (10.0, 12.0 / 20.0), out = std::pow (10.0, -6.0 / 20.0);
    CHECK_NEAR (probe.last, 0.25 * in, 1.0e-5);           // the core sees the input gain only
    CHECK_NEAR (buffer.getSample (1, 511), 0.25 * in * out, 1.0e-5); // output gain after the core

    probe.scale = 0.5f; // the core's processing reaches the output
    fill (buffer, 0.25f);
    strip.process (buffer, 2);
    CHECK_NEAR (buffer.getSample (0, 511), 0.25 * in * 0.5 * out, 1.0e-5);
}

TEST_CASE ("ChannelStrip: a latent core is reported, and Plugin Bypass returns exactly the delayed input")
{
    for (const int block : { 64, 512 })
    {
        StripHost host;
        Delay delay (100, false);
        Probe probe;
        probe.scale = 0.3f; // the wet signal differs from the dry
        FeatureChain core;
        core.add (delay);
        core.add (probe);
        ChannelStrip strip (core);
        strip.bind (host.state);
        strip.prepare ({ 48000.0, block, 2 });
        CHECK (strip.latencySamples() == 100);

        host.set (ids::pluginBypass, 1.0f);
        juce::AudioBuffer<float> buffer (2, 333);
        int n = 0;
        for (int i = 0; i < 4; ++i) // past the 10 ms crossfade
        {
            fillRamp (buffer, n);
            strip.process (buffer, 2);
        }
        float error = 0.0f;
        for (int i = 0; i < 10; ++i)
        {
            const int start = n;
            fillRamp (buffer, n);
            strip.process (buffer, 2);
            error = std::max (error, errorAgainstDelayedInput (buffer, start, 100));
        }
        CHECK (error == 0.0f);
    }
}

TEST_CASE ("ChannelStrip: an alignment delay is not reported, but Plugin Bypass stays aligned")
{
    StripHost host;
    Delay delay (50, true);
    FeatureChain core;
    core.add (delay);
    ChannelStrip strip (core);
    strip.bind (host.state);
    strip.prepare ({ 48000.0, 256, 2 });
    CHECK (strip.latencySamples() == 0);

    juce::AudioBuffer<float> buffer (2, 256);
    int n = 0;
    host.set (ids::pluginBypass, 1.0f);
    for (int i = 0; i < 4; ++i)
    {
        fillRamp (buffer, n);
        strip.process (buffer, 2);
    }
    const int start = n;
    fillRamp (buffer, n);
    strip.process (buffer, 2);
    CHECK (errorAgainstDelayedInput (buffer, start, 50) == 0.0f); // dry delayed with the wet
}

TEST_CASE ("ChannelStrip: Host Bypass delays by the reported latency only, and runs nothing")
{
    StripHost host;
    Delay latent (100, false), aligned (40, true);
    Probe probe;
    FeatureChain core;
    core.add (latent);
    core.add (aligned);
    core.add (probe);
    ChannelStrip strip (core);
    strip.bind (host.state);
    strip.prepare ({ 48000.0, 128, 2 });
    host.set (ids::inputGain, 6.0f); // ignored: nothing runs

    juce::AudioBuffer<float> buffer (2, 300);
    int n = 0;
    float error = 0.0f;
    for (int i = 0; i < 8; ++i)
    {
        const int start = n;
        fillRamp (buffer, n);
        strip.processBypassed (buffer, 2);
        error = std::max (error, errorAgainstDelayedInput (buffer, start, 100));
    }
    CHECK (error == 0.0f);
    CHECK (probe.last == 0.0f); // the core never ran
}

TEST_CASE ("ChannelStrip: a nested chain in the slot keeps its order")
{
    StripHost host;
    Probe a, b;
    a.scale = 2.0f;
    FeatureChain inner, core;
    inner.add (a);
    inner.add (b);
    core.add (inner);
    ChannelStrip strip (core);
    strip.bind (host.state);
    strip.prepare ({ 48000.0, 64, 1 });

    juce::AudioBuffer<float> buffer (1, 64);
    fill (buffer, 0.1f);
    strip.process (buffer, 1);
    CHECK (a.last == 0.1f);
    CHECK (b.last == 0.2f); // b ran after a
    CHECK (buffer.getSample (0, 63) == 0.2f);
}

TEST_CASE ("ChannelStrip: processing allocates nothing, also while parameters move")
{
    StripHost host;
    Delay delay (32, false);
    FeatureChain core;
    core.add (delay);
    ChannelStrip strip (core);
    strip.bind (host.state);
    strip.prepare ({ 96000.0, 256, 8 });

    juce::AudioBuffer<float> buffer (8, 700); // > prepared size: chunked
    int n = 0;
    long allocations = 0;
    for (int i = 0; i < 100; ++i)
    {
        if (i % 10 == 0)
        {
            host.set (ids::inputGain, static_cast<float> (i % 24 - 12));
            host.set (ids::pluginBypass, (i / 10) % 2 == 0 ? 1.0f : 0.0f);
        }
        fillRamp (buffer, n);
        const asx::test::ScopedAllocationCount count;
        if (i % 7 == 3)
            strip.processBypassed (buffer, 8);
        else
            strip.process (buffer, 8);
        allocations += count.count();
    }
    CHECK (allocations == 0);
}
