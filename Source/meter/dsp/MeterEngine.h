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

    MeterEngine() noexcept
    {
        for (auto& v : truePeakOut) v.store (0.0f, std::memory_order_relaxed);
        clearLoudnessOutputs();
    }

    //==========================================================================
    /** Non-real-time. loudnessWeights: BS.1770 Gi per channel (null = all 1.0). */
    void prepare (double sampleRate, int numChannels, const float* loudnessWeights)
    {
        level.prepare (sampleRate, numChannels);
        truePeak.reset();
        loudness.prepare (sampleRate, numChannels, loudnessWeights);
        channels = level.getNumChannels();
        appliedTruePeak = truePeakRequested.load (std::memory_order_relaxed);
        appliedLoudness = loudnessRequested.load (std::memory_order_relaxed);
        loudnessResetRequested.store (false, std::memory_order_relaxed);
        for (auto& v : truePeakOut) v.store (0.0f, std::memory_order_relaxed);
        clearLoudnessOutputs();
        truePeakActive.store (appliedTruePeak, std::memory_order_relaxed);
        loudnessActive.store (appliedLoudness, std::memory_order_relaxed);
    }

    //==========================================================================
    // Audio thread

    void process (const float* const* data, int numChannels, int numSamples) noexcept
    {
        applyRequests();
        level.process (data, numChannels, numSamples);

        const int n = std::min (numChannels, channels);
        if (data == nullptr || numSamples <= 0 || n <= 0)
            return;

        if (appliedTruePeak)
            for (int ch = 0; ch < n; ++ch)
                if (data[ch] != nullptr)
                    maxInto (truePeakOut[static_cast<std::size_t> (ch)], truePeak.process (ch, data[ch], numSamples));

        if (appliedLoudness && loudness.process (data, n, numSamples))
            publishLoudness();
    }

    /** Clears peak values gathered so far and tells the UI to clear its holds. */
    void resetHolds() noexcept
    {
        for (int ch = 0; ch < maxChannels; ++ch)
        {
            level.takePeak (ch);
            truePeakOut[static_cast<std::size_t> (ch)].store (0.0f, std::memory_order_relaxed);
        }
        momentarySinceRead.store (kNoValue, std::memory_order_relaxed);
        shortTermSinceRead.store (kNoValue, std::memory_order_relaxed);
        holdResetGeneration.fetch_add (1, std::memory_order_release);
    }

    /** Restarts the programme measurements: integrated, range, max M / S. */
    void resetLoudnessProgramme() noexcept
    {
        loudness.resetProgramme();
        publishLoudness();
    }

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
    float takeTruePeak (int channel) noexcept
    {
        if (channel < 0 || channel >= maxChannels)
            return 0.0f;
        return truePeakOut[static_cast<std::size_t> (channel)].exchange (0.0f, std::memory_order_relaxed);
    }

    Loudness getLoudness() const noexcept
    {
        Loudness l;
        l.momentary    = momentaryOut.load (std::memory_order_relaxed);
        l.shortTerm    = shortTermOut.load (std::memory_order_relaxed);
        l.integrated   = integratedOut.load (std::memory_order_relaxed);
        l.range        = rangeOut.load (std::memory_order_relaxed);
        l.momentaryMax = momentaryMaxOut.load (std::memory_order_relaxed);
        l.shortTermMax = shortTermMaxOut.load (std::memory_order_relaxed);
        return l;
    }

    /** Largest momentary / short-term loudness since the previous call (for hold indicators). */
    float takeMomentaryPeak() noexcept { return momentarySinceRead.exchange (kNoValue, std::memory_order_relaxed); }
    float takeShortTermPeak() noexcept { return shortTermSinceRead.exchange (kNoValue, std::memory_order_relaxed); }

    std::uint32_t getHoldResetGeneration() const noexcept { return holdResetGeneration.load (std::memory_order_acquire); }

private:
    static void maxInto (std::atomic<float>& slot, float value) noexcept
    {
        float prev = slot.load (std::memory_order_relaxed);
        while (value > prev && ! slot.compare_exchange_weak (prev, value, std::memory_order_relaxed))
        {
        }
    }

    void applyRequests() noexcept
    {
        const bool tp = truePeakRequested.load (std::memory_order_relaxed);
        if (tp != appliedTruePeak)
        {
            appliedTruePeak = tp;
            truePeak.reset();
            for (auto& v : truePeakOut) v.store (0.0f, std::memory_order_relaxed);
            truePeakActive.store (tp, std::memory_order_relaxed);
        }

        loudness.setMonoAsDualMono (dualMonoRequested.load (std::memory_order_relaxed));

        const bool lufs = loudnessRequested.load (std::memory_order_relaxed);
        if (lufs != appliedLoudness)
        {
            appliedLoudness = lufs;
            loudness.resetAll();
            clearLoudnessOutputs();
            loudnessActive.store (lufs, std::memory_order_relaxed);
        }

        if (loudnessResetRequested.exchange (false, std::memory_order_relaxed))
            resetLoudnessProgramme();
    }

    void publishLoudness() noexcept
    {
        const auto& r = loudness.getResults();
        momentaryOut.store (r.momentary, std::memory_order_relaxed);
        shortTermOut.store (r.shortTerm, std::memory_order_relaxed);
        integratedOut.store (r.integrated, std::memory_order_relaxed);
        rangeOut.store (r.range, std::memory_order_relaxed);
        momentaryMaxOut.store (r.momentaryMax, std::memory_order_relaxed);
        shortTermMaxOut.store (r.shortTermMax, std::memory_order_relaxed);
        maxInto (momentarySinceRead, r.momentary);
        maxInto (shortTermSinceRead, r.shortTerm);
    }

    void clearLoudnessOutputs() noexcept
    {
        for (auto* a : { &momentaryOut, &shortTermOut, &integratedOut, &rangeOut, &momentaryMaxOut,
                         &shortTermMaxOut, &momentarySinceRead, &shortTermSinceRead })
            a->store (kNoValue, std::memory_order_relaxed);
    }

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
