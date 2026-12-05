#include "framework/TestHarness.h"

#include "meter/dsp/LevelMeter.h"
#include "meter/dsp/MeterScale.h"

#include <atomic>
#include <limits>
#include <random>
#include <thread>
#include <vector>

using asx::meter::dsp::LevelMeter;
using asx::meter::dsp::RmsMode;

namespace
{
constexpr double kPi = 3.14159265358979323846;

/** Feeds `generator(channel, sampleIndex)` through the meter in blocks of `blockSize`. */
template <typename Gen>
void run (LevelMeter& meter, int numChannels, long numSamples, int blockSize, Gen&& generator, long startIndex = 0)
{
    std::vector<std::vector<float>> data (static_cast<std::size_t> (numChannels), std::vector<float> (static_cast<std::size_t> (blockSize)));
    std::vector<const float*> ptrs (static_cast<std::size_t> (numChannels));

    for (long pos = 0; pos < numSamples; pos += blockSize)
    {
        const int n = static_cast<int> (std::min<long> (blockSize, numSamples - pos));
        for (int ch = 0; ch < numChannels; ++ch)
        {
            for (int i = 0; i < n; ++i)
                data[static_cast<std::size_t> (ch)][static_cast<std::size_t> (i)] = generator (ch, startIndex + pos + i);
            ptrs[static_cast<std::size_t> (ch)] = data[static_cast<std::size_t> (ch)].data();
        }
        meter.process (ptrs.data(), numChannels, n);
    }
}

float sine (long i, double fs, double freq, double amp = 1.0)
{
    return static_cast<float> (amp * std::sin (2.0 * kPi * freq * static_cast<double> (i) / fs));
}

double db (float gain) { return 20.0 * std::log10 (static_cast<double> (gain)); }
} // namespace

TEST_CASE ("LevelMeter: idle before prepare")
{
    LevelMeter m;
    CHECK (m.getNumChannels() == 0);
    CHECK (m.getRms (0) == 0.0f);
    CHECK (m.takePeak (0) == 0.0f);
    CHECK (m.getRms (-1) == 0.0f);
    CHECK (m.getRms (LevelMeter::maxChannels) == 0.0f);
    const float* none[1] = { nullptr };
    m.process (none, 1, 64); // not prepared: must be a no-op
    CHECK (m.getRms (0) == 0.0f);
}

TEST_CASE ("LevelMeter: sliding RMS of a full-scale sine is -3.0103 dB")
{
    const double fs = 48000.0;
    LevelMeter m;
    m.prepare (fs, 1);
    run (m, 1, 48000, 64, [&] (int, long i) { return sine (i, fs, 1000.0); });
    CHECK_NEAR (db (m.getRms (0)), -3.0103, 0.001);
    CHECK_NEAR (m.takePeak (0), 1.0, 1.0e-4);
}

TEST_CASE ("LevelMeter: DC and silence")
{
    LevelMeter m;
    m.prepare (44100.0, 2);
    run (m, 2, 44100, 512, [] (int ch, long) { return ch == 0 ? 0.5f : 0.0f; });
    CHECK_NEAR (db (m.getRms (0)), -6.0206, 0.001);
    CHECK (m.getRms (1) == 0.0f);
    CHECK (m.takePeak (1) == 0.0f);
}

TEST_CASE ("LevelMeter: result does not depend on block size")
{
    const double fs = 48000.0;
    std::vector<float> results;
    for (int bs : { 1, 7, 64, 480, 4096 })
    {
        LevelMeter m;
        m.prepare (fs, 1);
        run (m, 1, 30000, bs, [&] (int, long i) { return sine (i, fs, 997.0, 0.25); });
        results.push_back (m.getRms (0));
    }
    for (auto r : results)
        CHECK_NEAR (r, results.front(), 1.0e-6);
}

TEST_CASE ("LevelMeter: window shorter than history only averages the window")
{
    const double fs = 48000.0;
    LevelMeter m;
    m.setWindowMs (100.0f);
    m.prepare (fs, 1);
    CHECK (m.getAppliedWindowSamples() == 4800);
    // 1 s of loud signal, then exactly one window of a quieter one: only the quiet one counts.
    run (m, 1, 48000, 256, [] (int, long) { return 1.0f; });
    run (m, 1, 4800, 256, [] (int, long) { return 0.1f; });
    CHECK_NEAR (db (m.getRms (0)), -20.0, 1.0e-3);
}

TEST_CASE ("LevelMeter: window changes are applied by the audio thread and clamped")
{
    LevelMeter m;
    m.prepare (48000.0, 1);
    m.setWindowMs (0.0f);
    CHECK (m.getWindowMs() == LevelMeter::kMinWindowMs);
    m.setWindowMs (1.0e9f);
    CHECK (m.getWindowMs() == LevelMeter::kMaxWindowMs);
    m.setWindowMs (std::numeric_limits<float>::quiet_NaN());
    CHECK (m.getWindowMs() == LevelMeter::kDefaultWindowMs);

    m.setWindowMs (12.5f); // fractional ms are kept (was truncated to int before)
    CHECK (m.getWindowMs() == 12.5f);
    run (m, 1, 64, 64, [] (int, long) { return 0.0f; });
    CHECK (m.getAppliedWindowSamples() == 600);

    m.setWindowMs (LevelMeter::kMaxWindowMs);
    m.prepare (192000.0, 1);
    CHECK (m.getAppliedWindowSamples() == 960000);
}

TEST_CASE ("LevelMeter: peaks between UI reads are never lost")
{
    // Regression for audit H1: 64-sample blocks, UI reading every 800 samples.
    LevelMeter m;
    m.prepare (48000.0, 1);
    std::mt19937 rng (3);
    int seen = 0, total = 0;
    for (int frame = 0; frame < 500; ++frame)
    {
        const int spikeBlock = static_cast<int> (rng() % 12);
        for (int b = 0; b < 12; ++b)
        {
            run (m, 1, 64, 64, [&] (int, long i) { return (b == spikeBlock && i == 5) ? 0.9f : 0.01f; });
        }
        ++total;
        if (m.takePeak (0) > 0.5f)
            ++seen;
    }
    CHECK (seen == total);
    // take resets
    CHECK (m.takePeak (0) == 0.0f);
}

TEST_CASE ("LevelMeter: non-finite samples do not poison the meter")
{
    // Regression for audit H3.
    for (auto mode : { RmsMode::SlidingWindow, RmsMode::Exponential })
    {
        LevelMeter m;
        m.setMode (mode);
        m.setWindowMs (50.0f);
        m.prepare (48000.0, 1);
        run (m, 1, 4800, 64, [] (int, long i) {
            if (i == 100) return std::numeric_limits<float>::infinity();
            if (i == 200) return std::numeric_limits<float>::quiet_NaN();
            return 0.5f;
        });
        CHECK (m.takeNonFiniteFlag());
        CHECK (! m.takeNonFiniteFlag());
        CHECK (std::isfinite (m.getRms (0)));
        run (m, 1, 48000, 64, [] (int, long) { return 0.5f; });
        CHECK_NEAR (db (m.getRms (0)), -6.0206, 0.01);
        CHECK (std::isfinite (m.takePeak (0)));
    }
}

TEST_CASE ("LevelMeter: silence after loud material reads exactly zero (no drift)")
{
    LevelMeter m;
    m.setWindowMs (300.0f);
    m.prepare (48000.0, 1);
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    run (m, 1, 48000L * 60, 64, [&] (int, long) { return u (rng); });
    run (m, 1, 2L * 14400, 64, [] (int, long) { return 0.0f; });
    CHECK (m.getRms (0) == 0.0f);
}

TEST_CASE ("LevelMeter: exponential mode converges to the true RMS")
{
    const double fs = 48000.0;
    LevelMeter m;
    m.setMode (RmsMode::Exponential);
    m.setWindowMs (50.0f);
    m.prepare (fs, 1);
    run (m, 1, 48000, 64, [&] (int, long i) { return sine (i, fs, 1000.0); });
    CHECK_NEAR (db (m.getRms (0)), -3.0103, 0.05);

    // Mode switch from the UI takes effect at the next block and restarts the measurement.
    m.setMode (RmsMode::SlidingWindow);
    run (m, 1, 64, 64, [] (int, long) { return 0.0f; });
    CHECK (m.getRms (0) == 0.0f);
}

TEST_CASE ("LevelMeter: reset request clears the history")
{
    LevelMeter m;
    m.prepare (48000.0, 1);
    run (m, 1, 48000, 64, [] (int, long) { return 1.0f; });
    CHECK (m.getRms (0) > 0.9f);
    m.requestReset();
    run (m, 1, 64, 64, [] (int, long) { return 0.0f; });
    CHECK (m.getRms (0) == 0.0f);
}

TEST_CASE ("LevelMeter: channel counts are clamped, extra buffer channels ignored")
{
    LevelMeter m;
    m.prepare (48000.0, LevelMeter::maxChannels + 5);
    CHECK (m.getNumChannels() == LevelMeter::maxChannels);

    // Buffer wider than prepared: only the prepared channels are measured, no out-of-bounds access.
    m.prepare (48000.0, 1);
    const int wide = LevelMeter::maxChannels + 3;
    run (m, wide, 4800, 64, [] (int, long) { return 1.0f; });
    CHECK (m.getRms (0) > 0.0f);
    for (int ch = 1; ch < LevelMeter::maxChannels; ++ch)
        CHECK (m.getRms (ch) == 0.0f);

    m.prepare (48000.0, 0);
    CHECK (m.getNumChannels() == 0);
    run (m, 1, 64, 64, [] (int, long) { return 1.0f; });
    CHECK (m.getRms (0) == 0.0f);
}

TEST_CASE ("LevelMeter: concurrent UI requests while processing (run under TSan)")
{
    // Audio thread processes while a UI thread changes the window, mode, resets and reads.
    // Correctness here is "no crash, values stay finite"; data races are what TSan reports.
    LevelMeter m;
    m.prepare (48000.0, LevelMeter::maxChannels);
    std::atomic<bool> stop { false };

    std::thread audio ([&] {
        std::vector<float> block (32, 0.5f);
        std::vector<const float*> ptrs (LevelMeter::maxChannels, block.data());
        while (! stop.load())
            m.process (ptrs.data(), LevelMeter::maxChannels, 32);
    });

    bool allFinite = true;
    for (int i = 0; i < 20000; ++i)
    {
        m.setWindowMs (static_cast<float> (1 + (i * 37) % 5000));
        if (i % 97 == 0) m.setMode (i % 2 ? RmsMode::Exponential : RmsMode::SlidingWindow);
        if (i % 13 == 0) m.requestReset();
        for (int ch = 0; ch < m.getNumChannels(); ++ch)
            allFinite = allFinite && std::isfinite (m.getRms (ch)) && std::isfinite (m.takePeak (ch));
    }
    stop = true;
    audio.join();
    CHECK (allFinite);
}

TEST_CASE ("LevelMeter: millisecond history matches the exact history (window in whole ms)")
{
    const double fs = 48000.0;
    using asx::meter::dsp::RmsHistory;
    for (float windowMs : { 1.0f, 10.0f, 300.0f, 5000.0f })
    {
        LevelMeter exact, ms;
        exact.setWindowMs (windowMs);
        ms.setWindowMs (windowMs);
        ms.setHistory (RmsHistory::Millisecond);
        exact.prepare (fs, 1);
        ms.prepare (fs, 1);
        // Feed a whole number of ms so both windows end at the same sample.
        auto gen = [&] (int, long i) { return sine (i, fs, 997.0, 0.5) + 0.1f * sine (i, fs, 50.0); };
        run (exact, 1, 48000L * 6, 480, gen);
        run (ms, 1, 48000L * 6, 480, gen);
        CHECK_NEAR (db (ms.getRms (0)), db (exact.getRms (0)), 1.0e-3);
        CHECK (ms.getAppliedWindowSamples() == exact.getAppliedWindowSamples());
    }

    // Fractional windows are rounded to whole ms; block size doesn't matter.
    LevelMeter a, b;
    a.setHistory (RmsHistory::Millisecond);
    b.setHistory (RmsHistory::Millisecond);
    a.setWindowMs (12.4f);
    a.prepare (fs, 1);
    b.prepare (fs, 1);
    run (a, 1, 4800, 7, [] (int, long) { return 0.25f; });
    CHECK (a.getAppliedWindowSamples() == 12 * 48);
    CHECK_NEAR (db (a.getRms (0)), -12.0412, 1.0e-3);
    b.setWindowMs (12.4f);
    run (b, 1, 4800, 4800, [] (int, long) { return 0.25f; });
    CHECK_NEAR (a.getRms (0), b.getRms (0), 1.0e-6);
}

TEST_CASE ("LevelMeter: exact history falls back to milliseconds above the memory budget")
{
    using asx::meter::dsp::RmsHistory;
    LevelMeter m;
    m.prepare (48000.0, 2);
    CHECK (m.isExactHistoryAvailable());

    m.prepare (192000.0, LevelMeter::maxChannels); // 64 ch * 5 s * 192 kHz is far above the budget
    CHECK (! m.isExactHistoryAvailable());
    CHECK (m.getHistory() == RmsHistory::Exact); // the request is kept...
    std::vector<std::vector<float>> data (LevelMeter::maxChannels, std::vector<float> (960, 0.5f));
    std::vector<const float*> ptrs;
    for (auto& d : data) ptrs.push_back (d.data());
    for (int i = 0; i < 300; ++i)
        m.process (ptrs.data(), LevelMeter::maxChannels, 960);
    CHECK_NEAR (db (m.getRms (LevelMeter::maxChannels - 1)), -6.0206, 1.0e-3); // ...and it still measures
}
