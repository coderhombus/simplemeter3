#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <vector>
#include <cmath>

namespace ASX
{

//==============================================================================
// Metering mode
//==============================================================================

/**
    Defines how RMS is calculated.
*/
enum class RMSMode
{
    SlidingWindow,   ///< True windowed RMS (original behavior, higher CPU)
    Exponential      ///< Exponential RMS (recommended, cheaper)
};

//==============================================================================
// RMSBuffer
//==============================================================================

/**
    @brief Real-time safe multi-channel RMS + peak meter.

    ARCHITECTURE
    --------------------------------------------------------------------------

    Audio Thread:
        - process(AudioBlock)
        - writes atomics only

    UI Thread:
        - reads atomics
        - applies BallisticsFilter / SmoothedValue
        - converts to dB

    No locks.
    No allocations in process().
    No UI reads from audio-owned memory.

    --------------------------------------------------------------------------
*/
template <typename FloatType>
class RMSBuffer
{
public:
    //==========================================================================
    // Construction
    //==========================================================================

    explicit RMSBuffer(RMSMode modeToUse = RMSMode::Exponential) noexcept
        : rmsMode(modeToUse)
    {
    }

    //==========================================================================
    // Configuration (NON real-time)
    //==========================================================================

    void prepare(double newSampleRate,
                 int newBlockSize,
                 int newNumChannels,
                 float rmsWindowMs = 300.0f)
    {
        jassert(newSampleRate > 0.0);
        jassert(newBlockSize > 0);
        jassert(newNumChannels > 0);

        sampleRate  = newSampleRate;
        blockSize   = newBlockSize;
        numChannels = newNumChannels;

        rmsWindowMsValue = rmsWindowMs;


        rmsValues = std::vector<std::atomic<FloatType>>(newNumChannels);
        peakValues = std::vector<std::atomic<FloatType>>(newNumChannels);

        for (int ch = 0; ch < newNumChannels; ++ch)
        {
            rmsValues[ch].store(FloatType(0), std::memory_order_relaxed);
            peakValues[ch].store(FloatType(0), std::memory_order_relaxed);
        }


        if (rmsMode == RMSMode::SlidingWindow)
            prepareSlidingRMS();
        else
            prepareExponentialRMS();
    }

    void reset() noexcept
    {
        for (auto& v : rmsValues)  v.store(0.0f);
        for (auto& v : peakValues) v.store(0.0f);

        std::fill(meanSquares.begin(), meanSquares.end(), FloatType(0));
        slidingSumSquares.assign(numChannels, 0.0);
        writePos.assign(numChannels, 0);
    }

    //==========================================================================
    // Audio Processing (REAL-TIME SAFE)
    //==========================================================================

    void process(juce::dsp::AudioBlock<const FloatType> block) noexcept
    {
        jassert(block.getNumChannels() == static_cast<size_t>(numChannels));

        for (size_t ch = 0; ch < block.getNumChannels(); ++ch)
        {
            const FloatType* samples = block.getChannelPointer(ch);
            const int numSamples = static_cast<int>(block.getNumSamples());

            FloatType peak = 0;

            for (int i = 0; i < numSamples; ++i)
            {
                const FloatType x = samples[i];
                peak = std::max(peak, std::abs(x));

                if (rmsMode == RMSMode::Exponential)
                {
                    meanSquares[ch] =
                        rmsAlpha * meanSquares[ch]
                      + (FloatType(1) - rmsAlpha) * x * x;
                }
                else
                {
                    // Sliding window RMS
                    const FloatType old = rmsRingBuffers[ch][writePos[ch]];
                    rmsRingBuffers[ch][writePos[ch]] = x;

                    slidingSumSquares[ch] +=
                        static_cast<double>(x * x)
                      - static_cast<double>(old * old);

                    if (++writePos[ch] >= rmsWindowSamples)
                        writePos[ch] = 0;
                }
            }

            const FloatType rms =
                (rmsMode == RMSMode::Exponential)
                    ? std::sqrt(meanSquares[ch])
                    : std::sqrt(slidingSumSquares[ch]
                                / static_cast<double>(rmsWindowSamples));

            rmsValues[ch].store(rms, std::memory_order_relaxed);
            peakValues[ch].store(peak, std::memory_order_relaxed);
        }
    }

    //==========================================================================
    // UI Thread Access (LOCK-FREE)
    //==========================================================================

    FloatType getRMSLinear(int channel) const noexcept
    {
        return rmsValues[channel].load(std::memory_order_relaxed);
    }

    FloatType getPeakLinear(int channel) const noexcept
    {
        return peakValues[channel].load(std::memory_order_relaxed);
    }

    FloatType getRMSdB(int channel, FloatType floorDb = -90.0f) const noexcept
    {
        return juce::Decibels::gainToDecibels(
            getRMSLinear(channel),
            floorDb);
    }

    FloatType getPeakdB(int channel, FloatType floorDb = -90.0f) const noexcept
    {
        return juce::Decibels::gainToDecibels(
            getPeakLinear(channel),
            floorDb);
    }

    int getNumChannels() const noexcept { return numChannels; }
    int getRMSWindowSize() { return rmsWindowMsValue; }
    void setRMSWindowSize(int val) { rmsWindowMsValue = val; prepareSlidingRMS();}
private:
    //==========================================================================
    // RMS Preparation
    //==========================================================================

    void prepareExponentialRMS()
    {
        meanSquares.assign(numChannels, FloatType(0));

        const FloatType tau =
            static_cast<FloatType>(rmsWindowMsValue * 0.001);

        rmsAlpha =
            std::exp(static_cast<FloatType>(-1.0 / (tau * sampleRate)));
    }

    void prepareSlidingRMS()
    {
        
        rmsWindowSamples = static_cast<int>(
            rmsWindowMsValue * 0.001 * sampleRate);

        rmsWindowSamples = std::max(1, rmsWindowSamples);

        rmsRingBuffers.resize(numChannels);
        slidingSumSquares.assign(numChannels, 0.0);
        writePos.assign(numChannels, 0);

        for (auto& buffer : rmsRingBuffers)
            buffer.assign(rmsWindowSamples, FloatType(0));
        reset();
    }

    //==========================================================================
    // Configuration
    //==========================================================================

    RMSMode rmsMode { RMSMode::Exponential };

    double sampleRate { 48000.0 };
    int blockSize     { 512 };
    int numChannels   { 2 };

    float rmsWindowMsValue { 300.0f };

    //==========================================================================
    // Exponential RMS
    //==========================================================================

    FloatType rmsAlpha { 0.99f };
    std::vector<FloatType> meanSquares;

    //==========================================================================
    // Sliding RMS
    //==========================================================================

    int rmsWindowSamples { 0 };
    std::vector<std::vector<FloatType>> rmsRingBuffers;
    std::vector<double> slidingSumSquares;
    std::vector<size_t> writePos;

    //==========================================================================
    // Audio → UI atomics
    //==========================================================================

    std::vector<std::atomic<FloatType>> rmsValues;
    std::vector<std::atomic<FloatType>> peakValues;
};

} // namespace ASX
