#pragma once

#include "meter/dsp/LevelMeter.h"
#include "meter/dsp/LoudnessMeter.h"
#include "meter/dsp/TruePeakDetector.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace asx::meter::dsp
{

/**
    One meter's measurements: sample peak + RMS (LevelMeter), optional true peak and optional
    loudness (momentary, short-term, integrated, range). No JUCE, no UI.

    Threads: prepare() non-real-time; process(), resetHolds() and resetLoudnessProgramme() on
    the audio thread; everything else on any thread (lock-free).
    Ownership: meter::MeterSection owns two (input and output); the UI reads them through it.

    What crosses to the UI, and how (accuracy does not depend on how often the UI reads):
      latest value        RMS, momentary, short-term, integrated, range, max M, max S
      max since last read sample peak, true peak (per channel), momentary and short-term
                          (for bar hold indicators); the UI takes them with exchange()
      reset generation    incremented when holds should be cleared (e.g. playback start); the
                          UI clears its holds when it sees a new value

    Enabling / disabling true peak or loudness and resetting loudness are requests applied by
    the audio thread at the start of the next block; disabled measurements cost nothing.
*/
class MeterEngine
{
public:
    static constexpr int maxChannels = kMaxChannels;
    static constexpr float kNoValue = LoudnessMeter::kNoValue;

    struct Loudness
    {
        float momentary = kNoValue, shortTerm = kNoValue, integrated = kNoValue, range = kNoValue;
        float momentaryMax = kNoValue, shortTermMax = kNoValue;
    };

    MeterEngine() noexcept;

    //==========================================================================
    /** Non-real-time. loudnessWeights: BS.1770 Gi per channel (null = all 1.0). */
    void prepare (double sampleRate, int numChannels, const float* loudnessWeights);

    //==========================================================================
    // Audio thread

    void process (const float* const* data, int numChannels, int numSamples) noexcept;

    /** Clears peak values gathered so far and tells the UI to clear its holds. */
    void resetHolds() noexcept;

    /** Restarts the programme measurements: integrated, range, max M / S. */
    void resetLoudnessProgramme() noexcept;

    //==========================================================================
    // Any thread

    void setTruePeakEnabled (bool shouldEnable) noexcept { truePeakRequested.store (shouldEnable, std::memory_order_relaxed); }
    void setLoudnessEnabled (bool shouldEnable) noexcept { loudnessRequested.store (shouldEnable, std::memory_order_relaxed); }
    void setMonoAsDualMono (bool dual) noexcept          { dualMonoRequested.store (dual, std::memory_order_relaxed); }
    void requestLoudnessReset() noexcept                 { loudnessResetRequested.store (true, std::memory_order_relaxed); }

    /** Whether the audio thread is currently measuring them (after the request was applied). */
    bool isTruePeakActive() const noexcept { return truePeakActive.load (std::memory_order_relaxed); }
    bool isLoudnessActive() const noexcept { return loudnessActive.load (std::memory_order_relaxed); }

    LevelMeter& getLevel() noexcept { return level; }
    const LevelMeter& getLevel() const noexcept { return level; }
    int getNumChannels() const noexcept { return level.getNumChannels(); }

    /** Largest true peak (linear) since the previous call; 0 when disabled. */
    float takeTruePeak (int channel) noexcept;

    Loudness getLoudness() const noexcept;

    /** Largest momentary / short-term loudness since the previous call (for hold indicators). */
    float takeMomentaryPeak() noexcept { return momentarySinceRead.exchange (kNoValue, std::memory_order_relaxed); }
    float takeShortTermPeak() noexcept { return shortTermSinceRead.exchange (kNoValue, std::memory_order_relaxed); }

    std::uint32_t getHoldResetGeneration() const noexcept { return holdResetGeneration.load (std::memory_order_acquire); }

private:
    static void maxInto (std::atomic<float>& slot, float value) noexcept;
    void applyRequests() noexcept;
    void publishLoudness() noexcept;
    void clearLoudnessOutputs() noexcept;

    LevelMeter level;
    TruePeakDetector truePeak;
    LoudnessMeter loudness;

    // Audio-owned
    int channels = 0;
    bool appliedTruePeak = false, appliedLoudness = false;

    // Shared
    std::array<std::atomic<float>, maxChannels> truePeakOut;
    std::atomic<float> momentaryOut { kNoValue }, shortTermOut { kNoValue }, integratedOut { kNoValue }, rangeOut { kNoValue };
    std::atomic<float> momentaryMaxOut { kNoValue }, shortTermMaxOut { kNoValue };
    std::atomic<float> momentarySinceRead { kNoValue }, shortTermSinceRead { kNoValue };
    std::atomic<bool> truePeakRequested { false }, loudnessRequested { false }, dualMonoRequested { false };
    std::atomic<bool> truePeakActive { false }, loudnessActive { false };
    std::atomic<bool> loudnessResetRequested { false };
    std::atomic<std::uint32_t> holdResetGeneration { 0 };
};

} // namespace asx::meter::dsp
