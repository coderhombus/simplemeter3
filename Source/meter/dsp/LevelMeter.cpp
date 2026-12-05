#include "LevelMeter.h"

namespace asx::meter::dsp
{
/** Pushes one value into a ring-buffered sliding sum of `window` entries (per sample: inlined into process()). */
template <typename T>
void LevelMeter::addToWindow (ChannelState& st, T* ring, std::size_t ringSize, std::size_t window, T value) noexcept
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

void LevelMeter::prepare (double newSampleRate, int numChannels)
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

void LevelMeter::process (const float* const* channelData, int numChannels, int numSamples) noexcept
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

RmsHistory LevelMeter::effectiveHistory (RmsHistory wanted) const noexcept
{
    return (wanted == RmsHistory::Exact && ! exactAvailable) ? RmsHistory::Millisecond : wanted;
}

void LevelMeter::applyRequests() noexcept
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

void LevelMeter::applyWindow() noexcept
{
    const double samples = std::round (static_cast<double> (appliedWindowMs) * 0.001 * sampleRate);
    windowSamples = std::clamp<std::size_t> (static_cast<std::size_t> (std::max (1.0, samples)), 1, capacity);
    windowBlocks  = std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (appliedWindowMs)), 1, kMsBlocks);

    const double tau = std::max (1.0e-6, static_cast<double> (appliedWindowMs) * 0.001);
    alpha = std::exp (-1.0 / (tau * sampleRate));
}

void LevelMeter::clearState() noexcept
{
    for (auto& st : state)
        st = ChannelState {};
    for (int ch = 0; ch < channels; ++ch)
        rmsOut[static_cast<std::size_t> (ch)].store (0.0f, std::memory_order_relaxed);
}

void LevelMeter::publishRms (int ch, double value) noexcept
{
    rmsOut[static_cast<std::size_t> (ch)].store (static_cast<float> (value), std::memory_order_relaxed);
}

void LevelMeter::accumulatePeak (int ch, float blockPeak) noexcept
{
    auto& slot = peakOut[static_cast<std::size_t> (ch)];
    float prev = slot.load (std::memory_order_relaxed);
    while (blockPeak > prev && ! slot.compare_exchange_weak (prev, blockPeak, std::memory_order_relaxed))
    {
    }
}
} // namespace asx::meter::dsp
