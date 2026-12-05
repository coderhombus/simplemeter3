// Metering cost per sample and channel, per feature (no JUCE).
//   xmake f -m release && xmake build simplemeter3_Bench && xmake run simplemeter3_Bench
// Numbers depend on the CPU; compare features with each other, and runs on the same machine.

#include "meter/dsp/LevelMeter.h"
#include "meter/dsp/LoudnessMeter.h"
#include "meter/dsp/MeterEngine.h"
#include "meter/dsp/TruePeakDetector.h"

#include <chrono>
#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdio>
#include <vector>

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 512;
constexpr double kSeconds = 4.0;

struct Signal
{
    std::vector<std::vector<float>> data;
    std::vector<const float*> pointers;

    explicit Signal (int channels)
        : data (static_cast<size_t> (channels), std::vector<float> (kBlock))
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            for (int i = 0; i < kBlock; ++i)
                data[static_cast<size_t> (ch)][static_cast<size_t> (i)] = 0.5f * std::sin (0.05f * static_cast<float> (i * (ch + 1)));
            pointers.push_back (data[static_cast<size_t> (ch)].data());
        }
    }
};

template <typename Fn>
double nsPerSampleChannel (int channels, Fn&& process)
{
    const long blocks = static_cast<long> (kSeconds * kSampleRate / kBlock);
    const auto start = std::chrono::steady_clock::now();
    for (long b = 0; b < blocks; ++b)
        process();
    const std::chrono::duration<double, std::nano> elapsed = std::chrono::steady_clock::now() - start;
    return elapsed.count() / (static_cast<double> (blocks) * kBlock * channels);
}

void run (int channels)
{
    Signal signal (channels);
    const float* const* data = signal.pointers.data();
    std::vector<float> weights (static_cast<size_t> (channels), 1.0f);

    asx::meter::dsp::LevelMeter exact, ms, expo;
    exact.prepare (kSampleRate, channels);
    ms.prepare (kSampleRate, channels);
    ms.setHistory (asx::meter::dsp::RmsHistory::Millisecond);
    expo.prepare (kSampleRate, channels);
    expo.setMode (asx::meter::dsp::RmsMode::Exponential);

    asx::meter::dsp::TruePeakDetector tp;
    asx::meter::dsp::LoudnessMeter lufs;
    lufs.prepare (kSampleRate, channels, weights.data());

    auto engine = std::make_unique<asx::meter::dsp::MeterEngine>();
    engine->prepare (kSampleRate, channels, weights.data());
    engine->setTruePeakEnabled (true);
    engine->setLoudnessEnabled (true);

    float tpMax = 0.0f;
    std::printf ("%2d channels  peak+RMS exact %5.2f  1 ms %5.2f  exponential %5.2f  true peak %5.2f  loudness %5.2f  all %5.2f  ns/sample/channel\n",
                 channels,
                 nsPerSampleChannel (channels, [&] { exact.process (data, channels, kBlock); }),
                 nsPerSampleChannel (channels, [&] { ms.process (data, channels, kBlock); }),
                 nsPerSampleChannel (channels, [&] { expo.process (data, channels, kBlock); }),
                 nsPerSampleChannel (channels, [&] { for (int ch = 0; ch < channels; ++ch) tpMax = std::max (tpMax, tp.process (ch, data[ch], kBlock)); }),
                 nsPerSampleChannel (channels, [&] { lufs.process (data, channels, kBlock); }),
                 nsPerSampleChannel (channels, [&] { engine->process (data, channels, kBlock); }));
    if (tpMax <= 0.0f)
        std::printf ("(unexpected: no true peak)\n");
}
} // namespace

int main()
{
    std::printf ("True peak: %s. %s build, %d-sample blocks at %.0f Hz\n", asx::meter::dsp::TruePeakDetector::simdName(),
                #ifdef NDEBUG
                 "Release",
                #else
                 "Debug",
                #endif
                 kBlock, kSampleRate);
    for (int channels : { 1, 2, 6, 12, 64 })
        run (channels);
    return 0;
}
