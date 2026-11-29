#pragma once

#include <JuceHeader.h>

#include "ChannelLayout.h"
#include "dsp/MeterEngine.h"
#include "state/MeterSettings.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

/** Editor-thread-only state that should survive closing and reopening the editor:
    the summary "max" readouts (infinite hold until reset). */
struct MeterHoldState
{
    float maxPeakDb = sm3::dsp::kFloorDb;
    float maxRmsDb  = sm3::dsp::kFloorDb;
    std::uint32_t seenResetGeneration = 0; ///< last MeterEngine reset generation applied
};

class Simplemeter3AudioProcessor : public juce::AudioProcessor
{
public:
    Simplemeter3AudioProcessor();
    ~Simplemeter3AudioProcessor() override = default;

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

    sm3::dsp::MeterEngine& getMeter (int index) noexcept { return meters[static_cast<size_t> (index)]; }

    /** Channel names / loudness weights of the current layout (updated in prepareToPlay).
        getLayoutGeneration() changes whenever it does, so the editor can copy it only then. */
    sm3::ChannelLayoutInfo getLayoutInfo() const;
    std::uint32_t getLayoutGeneration() const noexcept { return layoutGeneration.load (std::memory_order_acquire); }
    MeterHoldState& getHoldState (int index) noexcept { return holdStates[static_cast<size_t> (index)]; }

    sm3::state::MeterSettings getSettings() const;
    void setSettings (const sm3::state::MeterSettings& newSettings);

    /** Read-modify-write under the lock, so the GL thread (UI edits) and the message thread
        (editor size) can't overwrite each other's changes. */
    template <typename Fn>
    void updateSettings (Fn&& modify)
    {
        sm3::state::MeterSettings updated;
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
    void applyMeasurementSettings (const sm3::state::MeterSettings& s) noexcept;

    void handleTransport() noexcept;

    std::array<sm3::dsp::MeterEngine, numMeters> meters;
    std::array<MeterHoldState, numMeters> holdStates {}; // editor render thread only

    mutable std::mutex settingsMutex;
    sm3::state::MeterSettings settings;

    mutable std::mutex layoutMutex;
    juce::String guiLayout;

    mutable std::mutex channelLayoutMutex; // prepareToPlay writes, the editor reads
    sm3::ChannelLayoutInfo channelLayout;
    std::atomic<std::uint32_t> layoutGeneration { 0 };

    // Playback reset (audio thread reads; settings write)
    std::atomic<bool> resetHoldsOnPlayback { false }, resetLoudnessOnPlayback { false };
    bool wasPlaying = false; // audio thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Simplemeter3AudioProcessor)
};
