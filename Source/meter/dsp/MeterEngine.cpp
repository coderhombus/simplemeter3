#include "MeterEngine.h"

namespace asx::meter::dsp
{
MeterEngine::MeterEngine() noexcept
{
    for (auto& v : truePeakOut) v.store (0.0f, std::memory_order_relaxed);
    clearLoudnessOutputs();
}

void MeterEngine::prepare (double sampleRate, int numChannels, const float* loudnessWeights)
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

void MeterEngine::process (const float* const* data, int numChannels, int numSamples) noexcept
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

void MeterEngine::resetHolds() noexcept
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

void MeterEngine::resetLoudnessProgramme() noexcept
{
    loudness.resetProgramme();
    publishLoudness();
}

float MeterEngine::takeTruePeak (int channel) noexcept
{
    if (channel < 0 || channel >= maxChannels)
        return 0.0f;
    return truePeakOut[static_cast<std::size_t> (channel)].exchange (0.0f, std::memory_order_relaxed);
}

MeterEngine::Loudness MeterEngine::getLoudness() const noexcept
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

void MeterEngine::maxInto (std::atomic<float>& slot, float value) noexcept
{
    float prev = slot.load (std::memory_order_relaxed);
    while (value > prev && ! slot.compare_exchange_weak (prev, value, std::memory_order_relaxed))
    {
    }
}

void MeterEngine::applyRequests() noexcept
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

void MeterEngine::publishLoudness() noexcept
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

void MeterEngine::clearLoudnessOutputs() noexcept
{
    for (auto* a : { &momentaryOut, &shortTermOut, &integratedOut, &rangeOut, &momentaryMaxOut,
                     &shortTermMaxOut, &momentarySinceRead, &shortTermSinceRead })
        a->store (kNoValue, std::memory_order_relaxed);
}
} // namespace asx::meter::dsp
