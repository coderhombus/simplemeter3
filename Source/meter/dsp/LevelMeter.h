#pragma once

#include "meter/MeterConfig.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <vector>

namespace asx::meter::dsp
{

/** How the RMS value is integrated. */
enum class RmsMode : int
{
    SlidingWindow = 0, ///< Rectangular window over the last N samples (true windowed RMS).
    Exponential   = 1  ///< One-pole mean-square smoother; the window length is used as its time constant.
};

/** History kept for the sliding window. */
enum class RmsHistory : int
{
    Exact       = 0, ///< One squared sample per sample: window edges exact to the sample.
    Millisecond = 1  ///< One sum per 1 ms of audio: window quantised to whole ms, ~50-200x less memory.
};

/**
    Multichannel sample-peak + RMS level meter. No JUCE, no UI, so it can be unit tested.

    Threading contract
    ------------------
    - prepare()                : non-real-time, never concurrently with process()
                                 (JUCE's prepareToPlay / processBlock contract). Allocates.
    - process()                : audio thread. No allocation, no locks, noexcept.
    - every other public call  : any thread (UI). Lock-free; only touches atomics that are
                                 allocated once (fixed capacity), so they stay valid across prepare().

    Audio -> UI
    -----------
    - RMS: the value at the end of each block, per channel (a smoothed quantity, so the
      latest value is the right one to show).
    - Peak: max-accumulated on the audio side and taken with exchange(0) by the UI, so no
      transient is lost between two UI frames regardless of block size or frame rate.
      Each channel is independent; values of different channels are not a consistent
      snapshot of the same block (not needed for metering).

    UI -> audio
    -----------
    Window length, mode, history and reset are requests (atomics) applied by the audio thread
    at the start of the next block, so the UI never touches audio-owned buffers.

    Non-finite input samples (NaN/Inf) are treated as 0 and reported via takeNonFiniteFlag().

    Memory (sliding window)
    -----------------------
    - Exact: kMaxWindowMs of squared samples per channel, 4 bytes * 5 s * sampleRate
      (0.96 MB per channel at 48 kHz, 3.84 MB at 192 kHz). Only allocated while it fits in
      kExactHistoryBudget samples for all channels; above that (many channels at high rates)
      the meter uses the millisecond history and isExactHistoryAvailable() returns false.
    - Millisecond: 5000 sums per channel (40 kB), independent of the sample rate.
*/
class LevelMeter
{
public:
    static constexpr int maxChannels = kMaxChannels;
    static constexpr float kMinWindowMs = 1.0f;
    static constexpr float kMaxWindowMs = 5000.0f;
    static constexpr float kDefaultWindowMs = 300.0f;
    static constexpr std::size_t kExactHistoryBudget = 8u * 1024u * 1024u; // samples (32 MB) per meter
    static constexpr std::size_t kMsBlocks = static_cast<std::size_t> (kMaxWindowMs);

    static float clampWindowMs (float ms) noexcept
    {
        if (! std::isfinite (ms))
            return kDefaultWindowMs;
        return std::clamp (ms, kMinWindowMs, kMaxWindowMs);
    }

    LevelMeter() noexcept
    {
        for (auto& v : rmsOut)  v.store (0.0f, std::memory_order_relaxed);
        for (auto& v : peakOut) v.store (0.0f, std::memory_order_relaxed);
    }

    //==========================================================================
    // Non-real-time
    //==========================================================================

    /** Allocates the window history for the given rate and channel count.
        Channels beyond maxChannels are ignored. 0 channels is allowed (meter idle). */
    void prepare (double newSampleRate, int numChannels)
    {
        sampleRate = (newSampleRate > 0.0 && std::isfinite (newSampleRate)) ? newSampleRate : 48000.0;
        channels   = std::clamp (numChannels, 0, maxChannels);
        const auto numCh = static_cast<std::size_t> (channels);

        capacity = std::max<std::size_t> (1, static_cast<std::size_t> (std::ceil (kMaxWindowMs * 0.001 * sampleRate)));
        exactAvailable = capacity * numCh <= kExactHistoryBudget;
        if (exactAvailable)
            history.assign (capacity * numCh, 0.0f);
        else
            std::vector<float>().swap (history);
        exactHistoryAvailable.store (exactAvailable, std::memory_order_relaxed);

        msBlockLength = std::max<std::size_t> (1, static_cast<std::size_t> (std::lround (sampleRate * 0.001)));
        msHistory.assign (kMsBlocks * numCh, 0.0);

        appliedMode     = static_cast<RmsMode> (requestedMode.load (std::memory_order_relaxed));
        appliedHistory  = effectiveHistory (static_cast<RmsHistory> (requestedHistory.load (std::memory_order_relaxed)));
        appliedWindowMs = requestedWindowMs.load (std::memory_order_relaxed);
        applyWindow();
        clearState();
        resetRequested.store (false, std::memory_order_relaxed);

        for (auto& v : rmsOut)  v.store (0.0f, std::memory_order_relaxed);
        for (auto& v : peakOut) v.store (0.0f, std::memory_order_relaxed);

        activeChannels.store (channels, std::memory_order_release);
    }

    //==========================================================================
    // Audio thread
    //==========================================================================

    /** Measures one block. Extra channels beyond the prepared count are ignored. */
    void process (const float* const* channelData, int numChannels, int numSamples) noexcept
    {
        applyRequests();

        const int numToProcess = std::min (numChannels, channels);
        if (channelData == nullptr || numSamples <= 0 || numToProcess <= 0)
            return;

        bool sawNonFinite = false;

        for (int ch = 0; ch < numToProcess; ++ch)
        {
            const float* samples = channelData[ch];
            if (samples == nullptr)
                continue;

            auto& st = state[static_cast<std::size_t> (ch)];
            float blockPeak = 0.0f;

            if (appliedMode == RmsMode::Exponential)
            {
                double ms = st.meanSquare;
                for (int i = 0; i < numSamples; ++i)
                {
                    float x = samples[i];
                    if (! std::isfinite (x)) { x = 0.0f; sawNonFinite = true; }
                    blockPeak = std::max (blockPeak, std::abs (x));
                    ms = alpha * ms + (1.0 - alpha) * static_cast<double> (x) * static_cast<double> (x);
                }
                st.meanSquare = ms;
                publishRms (ch, std::sqrt (std::max (0.0, ms)));
            }
            else if (appliedHistory == RmsHistory::Exact)
            {
                float* ring = history.data() + capacity * static_cast<std::size_t> (ch);

                for (int i = 0; i < numSamples; ++i)
                {
                    float x = samples[i];
                    if (! std::isfinite (x)) { x = 0.0f; sawNonFinite = true; }
                    blockPeak = std::max (blockPeak, std::abs (x));

                    const float sq = x * x;
                    addToWindow (st, ring, capacity, windowSamples, sq);
                }

                // The mean is over the full window (silence before the first samples), as before.
                publishRms (ch, std::sqrt (std::max (0.0, st.sum) / static_cast<double> (windowSamples)));
            }
            else // Millisecond history
            {
                double* ring = msHistory.data() + kMsBlocks * static_cast<std::size_t> (ch);

                for (int i = 0; i < numSamples; ++i)
                {
                    float x = samples[i];
                    if (! std::isfinite (x)) { x = 0.0f; sawNonFinite = true; }
                    blockPeak = std::max (blockPeak, std::abs (x));

                    st.partial += static_cast<double> (x) * static_cast<double> (x);
                    if (++st.partialCount == msBlockLength)
                    {
                        addToWindow (st, ring, kMsBlocks, windowBlocks, st.partial);
                        st.partial = 0.0;
                        st.partialCount = 0;
                    }
                }

                // Completed 1 ms blocks only: the window moves in 1 ms steps.
                publishRms (ch, std::sqrt (std::max (0.0, st.sum)
                                           / (static_cast<double> (windowBlocks) * static_cast<double> (msBlockLength))));
            }

            accumulatePeak (ch, blockPeak);
        }

        if (sawNonFinite)
            nonFiniteSeen.store (true, std::memory_order_relaxed);
    }

    //==========================================================================
    // Any thread (UI)
    //==========================================================================

    void setWindowMs (float ms) noexcept       { requestedWindowMs.store (clampWindowMs (ms), std::memory_order_relaxed); }
    float getWindowMs() const noexcept         { return requestedWindowMs.load (std::memory_order_relaxed); }

    void setMode (RmsMode mode) noexcept       { requestedMode.store (static_cast<int> (mode), std::memory_order_relaxed); }
    RmsMode getMode() const noexcept           { return static_cast<RmsMode> (requestedMode.load (std::memory_order_relaxed)); }

    void setHistory (RmsHistory h) noexcept    { requestedHistory.store (static_cast<int> (h), std::memory_order_relaxed); }
    RmsHistory getHistory() const noexcept     { return static_cast<RmsHistory> (requestedHistory.load (std::memory_order_relaxed)); }

    /** False when the exact history would exceed the memory budget at the prepared rate and
        channel count; the millisecond history is used instead. */
    bool isExactHistoryAvailable() const noexcept { return exactHistoryAvailable.load (std::memory_order_relaxed); }

    /** Clears the measurement history at the start of the next block. */
    void requestReset() noexcept               { resetRequested.store (true, std::memory_order_relaxed); }

    /** Channels measured since the last prepare() (0 before the first prepare). */
    int getNumChannels() const noexcept        { return activeChannels.load (std::memory_order_acquire); }

    /** Latest RMS, linear. 0 for channels that are not active. */
    float getRms (int channel) const noexcept
    {
        if (channel < 0 || channel >= maxChannels)
            return 0.0f;
        return rmsOut[static_cast<std::size_t> (channel)].load (std::memory_order_relaxed);
    }

    /** Largest sample magnitude since the previous call, linear; resets it to 0. */
    float takePeak (int channel) noexcept
    {
        if (channel < 0 || channel >= maxChannels)
            return 0.0f;
        return peakOut[static_cast<std::size_t> (channel)].exchange (0.0f, std::memory_order_relaxed);
    }

    /** True if a NaN/Inf sample was seen since the previous call. */
    bool takeNonFiniteFlag() noexcept          { return nonFiniteSeen.exchange (false, std::memory_order_relaxed); }

    /** Window length in samples currently used by the audio thread (for tests/diagnostics). */
    std::size_t getAppliedWindowSamples() const noexcept
    {
        return appliedHistory == RmsHistory::Exact ? windowSamples : windowBlocks * msBlockLength;
    }

private:
    struct ChannelState
    {
        double meanSquare = 0.0; // exponential
        double sum = 0.0;        // sliding: running sum of the window
        double fresh = 0.0;      // sliding: exact partial sum since the last checkpoint
        double partial = 0.0;    // millisecond history: current 1 ms block
        std::size_t partialCount = 0;
        std::size_t writePos = 0;
        std::size_t readPos = 0; // oldest entry in the window (valid once filled)
        std::size_t filled = 0;
        std::size_t freshCount = 0;
    };

    /** Pushes one value into a ring-buffered sliding sum of `window` entries. */
    template <typename T>
    static void addToWindow (ChannelState& st, T* ring, std::size_t ringSize, std::size_t window, T value) noexcept
    {
        // The entry leaving the window (once the window has filled since the last reset).
        if (st.filled >= window)
        {
            st.sum -= static_cast<double> (ring[st.readPos]);
            if (++st.readPos == ringSize)
                st.readPos = 0;
        }
        else
        {
            ++st.filled;
        }

        ring[st.writePos] = value;
        st.sum += static_cast<double> (value);
        if (++st.writePos == ringSize)
            st.writePos = 0;

        // Exact recompute without a spike: 'fresh' accumulates the values added since the last
        // checkpoint; after `window` of them it equals the window sum exactly (no drift).
        st.fresh += static_cast<double> (value);
        if (++st.freshCount == window)
        {
            st.sum = st.fresh;
            st.fresh = 0.0;
            st.freshCount = 0;
        }
    }

    RmsHistory effectiveHistory (RmsHistory wanted) const noexcept
    {
        return (wanted == RmsHistory::Exact && ! exactAvailable) ? RmsHistory::Millisecond : wanted;
    }

    void applyRequests() noexcept
    {
        const auto mode    = static_cast<RmsMode> (requestedMode.load (std::memory_order_relaxed));
        const auto hist    = effectiveHistory (static_cast<RmsHistory> (requestedHistory.load (std::memory_order_relaxed)));
        const float ms     = requestedWindowMs.load (std::memory_order_relaxed);
        bool needsClear = resetRequested.exchange (false, std::memory_order_relaxed);

        if (mode != appliedMode || hist != appliedHistory || ms != appliedWindowMs)
        {
            appliedMode = mode;
            appliedHistory = hist;
            appliedWindowMs = ms;
            applyWindow();
            needsClear = true;
        }

        if (needsClear)
            clearState();
    }

    void applyWindow() noexcept
    {
        const double samples = std::round (static_cast<double> (appliedWindowMs) * 0.001 * sampleRate);
        windowSamples = std::clamp<std::size_t> (static_cast<std::size_t> (std::max (1.0, samples)), 1, capacity);
        windowBlocks  = std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (appliedWindowMs)), 1, kMsBlocks);

        const double tau = std::max (1.0e-6, static_cast<double> (appliedWindowMs) * 0.001);
        alpha = std::exp (-1.0 / (tau * sampleRate));
    }

    /** O(channels): ring contents need no clearing because 'filled' restarts at 0. */
    void clearState() noexcept
    {
        for (auto& st : state)
            st = ChannelState {};
        for (int ch = 0; ch < channels; ++ch)
            rmsOut[static_cast<std::size_t> (ch)].store (0.0f, std::memory_order_relaxed);
    }

    void publishRms (int ch, double value) noexcept
    {
        rmsOut[static_cast<std::size_t> (ch)].store (static_cast<float> (value), std::memory_order_relaxed);
    }

    void accumulatePeak (int ch, float blockPeak) noexcept
    {
        auto& slot = peakOut[static_cast<std::size_t> (ch)];
        float prev = slot.load (std::memory_order_relaxed);
        while (blockPeak > prev && ! slot.compare_exchange_weak (prev, blockPeak, std::memory_order_relaxed))
        {
        }
    }

    // Audio-owned (prepare / process only)
    double sampleRate = 48000.0;
    int channels = 0;
    std::size_t capacity = 1;
    std::size_t windowSamples = 1;
    std::size_t windowBlocks = 1;
    std::size_t msBlockLength = 48;
    bool exactAvailable = true;
    double alpha = 0.0;
    RmsMode appliedMode = RmsMode::SlidingWindow;
    RmsHistory appliedHistory = RmsHistory::Exact;
    float appliedWindowMs = kDefaultWindowMs;
    std::vector<float> history;    // exact: capacity * channels squared samples
    std::vector<double> msHistory; // millisecond: kMsBlocks * channels sums
    std::array<ChannelState, maxChannels> state {};

    // Shared (fixed capacity, never reallocated)
    std::array<std::atomic<float>, maxChannels> rmsOut;
    std::array<std::atomic<float>, maxChannels> peakOut;
    std::atomic<int> activeChannels { 0 };
    std::atomic<float> requestedWindowMs { kDefaultWindowMs };
    std::atomic<int> requestedMode { static_cast<int> (RmsMode::SlidingWindow) };
    std::atomic<int> requestedHistory { static_cast<int> (RmsHistory::Exact) };
    std::atomic<bool> exactHistoryAvailable { true };
    std::atomic<bool> resetRequested { false };
    std::atomic<bool> nonFiniteSeen { false };

    static_assert (std::atomic<float>::is_always_lock_free, "audio -> UI floats must be lock-free");
};

} // namespace asx::meter::dsp
