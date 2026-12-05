#pragma once

#include <JuceHeader.h>

#include "features/channelstrip/ChannelStrip.h"
#include "framework/processing/FeatureChain.h"
#include "framework/state/EditorState.h"
#include "framework/state/PluginStateSerializer.h"
#include "framework/state/StateStore.h"
#include "meter/MeterSection.h"
#include "meter/MeterSettings.h"

namespace asx::app
{
/**
    SimpleMeter3's AudioProcessor: composition only. It owns
    - the meters (meter::MeterSection), reading the input before the channel strip and the
      output after it;
    - the channel strip (features::ChannelStrip) and this plugin's own processing, `core`,
      which runs in the strip's insert slot (empty: SimpleMeter3 only measures);
    - the parameters (APVTS, built from app/Parameters.h) and Host Bypass;
    - the saved non-parameter state: meter settings and editor state (StateStores), written
      and read by one versioned PluginStateSerializer.

    Threads: JUCE's contract. prepareToPlay / releaseResources / state save and load on the
    message thread (or the host's equivalent), never concurrently with processBlock;
    processBlock on the audio thread, lock-free and allocation-free (see tests/app). The
    editor reaches the meters and stores through the accessors below.
*/
class PluginProcessor : public juce::AudioProcessor
{
public:
    PluginProcessor();
    ~PluginProcessor() override = default;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    /** "Host Bypass": the VST3 standard's bypass parameter, which hosts wire to their own
        bypass button. Supplied by the plugin so JUCE doesn't add an anonymous "Bypass" of its
        own. Hidden from the parameter list and not automatable; when on, audio passes through
        unchanged (delayed by the plugin's latency). Separate from "Plugin Bypass". */
    juce::AudioProcessorParameter* getBypassParameter() const override { return hostBypass.get(); }
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    //==============================================================================
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return JucePlugin_WantsMidiInput != 0; }
    bool producesMidi() const override { return JucePlugin_ProducesMidiOutput != 0; }
    bool isMidiEffect() const override { return JucePlugin_IsMidiEffect != 0; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; } // some hosts misbehave with 0
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    // Editor access. Meters: see MeterSection for threads. Settings and editor state are
    // StateStores: copied under a short lock from the message and render threads, never the
    // audio thread (measurement settings reach it through MeterSection's atomics).

    meter::MeterSection& getMeters() noexcept { return meters; }
    fw::state::StateStore<meter::MeterSettings>& meterSettings() noexcept { return meterSettingsStore; }
    fw::state::StateStore<fw::state::EditorState>& editorState() noexcept { return editorStateStore; }

private:
    // Declaration order is construction order: the stores push to the meters, and the
    // serializer refers to the stores and the parameters.
    meter::MeterSection meters;
    fw::state::StateStore<meter::MeterSettings> meterSettingsStore;
    fw::state::StateStore<fw::state::EditorState> editorStateStore;

public:
    juce::AudioProcessorValueTreeState params;

private:
    fw::state::PluginStateSerializer stateSerializer;

    // Processing. `core` is this plugin's own processing: add its features in the constructor;
    // it runs in the channel strip's insert slot, between input gain and output gain (see
    // ChannelStrip). The input meter reads before the strip, the output meter after it.
    fw::FeatureChain core;
    features::ChannelStrip channelStrip { core };

    std::unique_ptr<juce::AudioParameterBool> hostBypass; // not in getParameters(): see getBypassParameter()

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
} // namespace asx::app
