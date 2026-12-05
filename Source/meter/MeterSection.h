#pragma once

#include <JuceHeader.h>

#include "meter/ChannelLayoutInfo.h"
#include "meter/MeterHoldState.h"
#include "meter/dsp/MeterEngine.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace asx::meter
{
struct MeterSettings;

/**
    The processor side of the metering feature: an input and an output meter, the channel
    layout they measure, and the resets that follow the host's transport.

    Owned by the processor (by value) and outlives every editor.

    Threads
    -------
    - prepare(): message thread (from prepareToPlay), never while process* runs.
    - processInput() / processOutput() / handleTransport(): audio thread; lock-free, no allocation.
    - applySettings(), requestLoudnessReset(): any thread (atomics in MeterEngine).
    - getLayoutInfo(): any thread except the audio thread (short lock; it is copied only
      when getLayoutGeneration() changes).
    - getEngine(), getHoldState(): the engines are lock-free from any thread; hold states are
      UI state, touched only by the editor's render callback.
*/
class MeterSection
{
public:
    enum Index { input = 0, output = 1, count = 2 };

    /** Message thread. Describes the bus layout (names, BS.1770 weights) and prepares both
        engines. The first block that is playing afterwards counts as a playback start. */
    void prepare (double sampleRate, const juce::AudioChannelSet& layout, int numInputChannels, int numOutputChannels);

    /** Audio thread. Resets holds / loudness on a playback start, as the settings ask.
        Call once per block, before processInput(). Hosts without transport information
        never trigger it; loop wraps and seeks while playing are not starts. */
    void handleTransport (juce::AudioPlayHead* playHead) noexcept;

    /** Audio thread. Measure the block before / after the plugin's processing. */
    void processInput (const juce::AudioBuffer<float>& buffer, int numChannels) noexcept;
    void processOutput (const juce::AudioBuffer<float>& buffer, int numChannels) noexcept;

    /** Any thread. Measurement settings (RMS window, true peak, loudness, playback resets). */
    void applySettings (const MeterSettings& settings) noexcept;

    /** Any thread. Starts a new loudness measurement on both meters (integrated, LRA, maxima);
        applied by the audio thread at the start of its next block. */
    void requestLoudnessReset() noexcept;

    bool isLoudnessActive() const noexcept;

    dsp::MeterEngine& getEngine (int index) noexcept { return engines[static_cast<size_t> (index)]; }
    const dsp::MeterEngine& getEngine (int index) const noexcept { return engines[static_cast<size_t> (index)]; }
    MeterHoldState& getHoldState (int index) noexcept { return holdStates[static_cast<size_t> (index)]; }

    ChannelLayoutInfo getLayoutInfo() const;
    std::uint32_t getLayoutGeneration() const noexcept { return layoutGeneration.load (std::memory_order_acquire); }

private:
    std::array<dsp::MeterEngine, count> engines;
    std::array<MeterHoldState, count> holdStates {};

    mutable std::mutex layoutMutex; // prepare() writes, the editor reads
    ChannelLayoutInfo layoutInfo;
    std::atomic<std::uint32_t> layoutGeneration { 0 };

    std::atomic<bool> resetHoldsOnPlayback { false }, resetLoudnessOnPlayback { false };
    bool wasPlaying = false; // audio thread
};
} // namespace asx::meter
