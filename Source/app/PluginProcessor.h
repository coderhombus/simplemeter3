#pragma once

#include <JuceHeader.h>

#include "meter/MeterSection.h"
#include "meter/MeterSettings.h"

#include <mutex>

namespace asx::app
{
class PluginProcessor : public juce::AudioProcessor
{
public:
    PluginProcessor();
    ~PluginProcessor() override = default;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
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
    // Editor access. Meters: see MeterSection for threads. Settings and the GUI layout are
    // copied under a mutex, used from the message and GL threads, never the audio thread.

    meter::MeterSection& getMeters() noexcept { return meters; }

    meter::MeterSettings getSettings() const;
    void setSettings (const meter::MeterSettings& newSettings);

    /** Read-modify-write under the lock, so the GL thread (UI edits) and the message thread
        (editor size) can't overwrite each other's changes. */
    template <typename Fn>
    void updateSettings (Fn&& modify)
    {
        meter::MeterSettings updated;
        {
            const std::scoped_lock lock (settingsMutex);
            modify (settings);
            settings = settings.sanitised();
            updated = settings;
        }
        meters.applySettings (updated);
    }

    juce::String getGuiLayout() const;
    void setGuiLayout (const juce::String& layout);

    juce::AudioProcessorValueTreeState params;

private:
    meter::MeterSection meters;

    mutable std::mutex settingsMutex;
    meter::MeterSettings settings;

    mutable std::mutex layoutMutex;
    juce::String guiLayout;


    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
} // namespace asx::app
