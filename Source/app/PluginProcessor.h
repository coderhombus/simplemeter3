#pragma once

#include <JuceHeader.h>

#include "meter/ChannelLayoutInfo.h"
#include "meter/MeterHoldState.h"
#include "meter/dsp/MeterEngine.h"
#include "meter/MeterSettings.h"

#include <array>
#include <atomic>
#include <cstdint>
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
    // Editor access. Meters: lock-free from any thread (see LevelMeter). Settings and
    // layout: copied under a mutex, used from the message and GL threads, never the audio thread.

    enum MeterIndex { inputMeterIndex = 0, outputMeterIndex = 1, numMeters = 2 };

    meter::dsp::MeterEngine& getMeter (int index) noexcept { return meters[static_cast<size_t> (index)]; }

    /** Channel names / loudness weights of the current layout (updated in prepareToPlay).
        getLayoutGeneration() changes whenever it does, so the editor can copy it only then. */
    meter::ChannelLayoutInfo getLayoutInfo() const;
    std::uint32_t getLayoutGeneration() const noexcept { return layoutGeneration.load (std::memory_order_acquire); }
    meter::MeterHoldState& getHoldState (int index) noexcept { return holdStates[static_cast<size_t> (index)]; }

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
        applyMeasurementSettings (updated);
    }

    juce::String getGuiLayout() const;
    void setGuiLayout (const juce::String& layout);

    juce::AudioProcessorValueTreeState params;

private:
    void applyMeasurementSettings (const meter::MeterSettings& s) noexcept;

    void handleTransport() noexcept;

    std::array<meter::dsp::MeterEngine, numMeters> meters;
    std::array<meter::MeterHoldState, numMeters> holdStates {}; // editor render thread only

    mutable std::mutex settingsMutex;
    meter::MeterSettings settings;

    mutable std::mutex layoutMutex;
    juce::String guiLayout;

    mutable std::mutex channelLayoutMutex; // prepareToPlay writes, the editor reads
    meter::ChannelLayoutInfo channelLayout;
    std::atomic<std::uint32_t> layoutGeneration { 0 };

    // Playback reset (audio thread reads; settings write)
    std::atomic<bool> resetHoldsOnPlayback { false }, resetLoudnessOnPlayback { false };
    bool wasPlaying = false; // audio thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
} // namespace asx::app
