#pragma once

#include "../PluginConfig.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <vector>

namespace sm3::dsp
{

/** How the RMS value is integrated. */
enum class RmsMode : int
{
    SlidingWindow = 0, ///< Rectangular window over the last N samples (true windowed RMS).
    Exponential   = 1  ///< One-pole mean-square smoother; the window length is used as its time constant.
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
    Window length, mode and reset are requests (atomics) applied by the audio thread at
    the start of the next block, so the UI never touches audio-owned buffers.

    Non-finite input samples (NaN/Inf) are treated as 0 and reported via takeNonFiniteFlag().

    Memory: the sliding window keeps kMaxWindowMs of squared samples per prepared channel,
    i.e. 4 bytes * kMaxWindowMs/1000 * sampleRate * channels (3.84 MB per channel at 192 kHz).
*/
class LevelMeter
{
public:
    static constexpr int maxChannels = config::kMaxChannels;
    static constexpr float kMinWindowMs = 1.0f;
    static constexpr float kMaxWindowMs = 5000.0f;
    static constexpr float kDefaultWindowMs = 300.0f;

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

        capacity = std::max<std::size_t> (1, static_cast<std::size_t> (std::ceil (kMaxWindowMs * 0.001 * sampleRate)));
        history.assign (capacity * static_cast<std::size_t> (channels), 0.0f);

        appliedMode     = static_cast<RmsMode> (requestedMode.load (std::memory_order_relaxed));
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
            else
            {
                float* ring = history.data() + capacity * static_cast<std::size_t> (ch);

                for (int i = 0; i < numSamples; ++i)
                {
                    float x = samples[i];
                    if (! std::isfinite (x)) { x = 0.0f; sawNonFinite = true; }
                    blockPeak = std::max (blockPeak, std::abs (x));

                    const float sq = x * x;

                    // Sample leaving the window (only once the window has filled since the last reset).
                    if (st.filled >= windowSamples)
                    {
                        const std::size_t oldPos = (st.writePos + capacity - windowSamples) % capacity;
                        st.sum -= static_cast<double> (ring[oldPos]);
                    }
                    else
                    {
                        ++st.filled;
                    }

                    ring[st.writePos] = sq;
                    st.sum += static_cast<double> (sq);
                    if (++st.writePos == capacity)
                        st.writePos = 0;

                    // Exact recompute without a spike: 'fresh' accumulates the squares added since the
                    // last checkpoint; after windowSamples of them it equals the window sum exactly.
                    st.fresh += static_cast<double> (sq);
                    if (++st.freshCount == windowSamples)
                    {
                        st.sum = st.fresh;
                        st.fresh = 0.0;
                        st.freshCount = 0;
                    }
                }

                // The mean is over the full window (silence before the first samples), as before.
                publishRms (ch, std::sqrt (std::max (0.0, st.sum) / static_cast<double> (windowSamples)));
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
    std::size_t getAppliedWindowSamples() const noexcept { return windowSamples; }

private:
    struct ChannelState
    {
        double meanSquare = 0.0; // exponential
        double sum = 0.0;        // sliding: running sum of the window
        double fresh = 0.0;      // sliding: exact partial sum since the last checkpoint
        std::size_t writePos = 0;
        std::size_t filled = 0;
        std::size_t freshCount = 0;
    };

    void applyRequests() noexcept
    {
        const auto mode = static_cast<RmsMode> (requestedMode.load (std::memory_order_relaxed));
        const float ms  = requestedWindowMs.load (std::memory_order_relaxed);
        bool needsClear = resetRequested.exchange (false, std::memory_order_relaxed);

        if (mode != appliedMode || ms != appliedWindowMs)
        {
            appliedMode = mode;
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

        const double tau = std::max (1.0e-6, static_cast<double> (appliedWindowMs) * 0.001);
        alpha = std::exp (-1.0 / (tau * sampleRate));
    }

    /** O(channels): the ring contents need no clearing because 'filled' restarts at 0. */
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
    double alpha = 0.0;
    RmsMode appliedMode = RmsMode::SlidingWindow;
    float appliedWindowMs = kDefaultWindowMs;
    std::vector<float> history; // capacity * channels squared samples
    std::array<ChannelState, maxChannels> state {};

    // Shared (fixed capacity, never reallocated)
    std::array<std::atomic<float>, maxChannels> rmsOut;
    std::array<std::atomic<float>, maxChannels> peakOut;
    std::atomic<int> activeChannels { 0 };
    std::atomic<float> requestedWindowMs { kDefaultWindowMs };
    std::atomic<int> requestedMode { static_cast<int> (RmsMode::SlidingWindow) };
    std::atomic<bool> resetRequested { false };
    std::atomic<bool> nonFiniteSeen { false };

    static_assert (std::atomic<float>::is_always_lock_free, "audio -> UI floats must be lock-free");
};

} // namespace sm3::dsp
