// The shared loudness building blocks (Source/dsp): K-weighting and the sliding window.
// LoudnessMeter's tests (tests/meter/LoudnessTests.cpp) cover them inside the meter.

#include "framework/TestHarness.h"

#include "dsp/KWeighting.h"
#include "dsp/LoudnessWindow.h"
#include "dsp/Lufs.h"

#include <cmath>
#include <vector>

using asx::dsp::energyToLufs;
using asx::dsp::KWeighting;
using asx::dsp::KWeightingState;
using asx::dsp::LoudnessWindow;

namespace
{
constexpr double kPi = 3.14159265358979323846;

std::vector<float> sine (double fs, double hz, double amplitude, int n)
{
    std::vector<float> x (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = static_cast<float> (amplitude * std::sin (2.0 * kPi * hz * i / fs));
    return x;
}
} // namespace

TEST_CASE ("dsp::energyToLufs: -0.691 + 10 log10, -inf for silence")
{
    CHECK_NEAR (energyToLufs (1.0), -0.691, 1.0e-12);
    CHECK_NEAR (energyToLufs (0.1), -10.691, 1.0e-12);
    CHECK (std::isinf (energyToLufs (0.0)) && energyToLufs (0.0) < 0.0);
    CHECK (std::isinf (asx::dsp::kNoLoudness) && asx::dsp::kNoLoudness < 0.0f);
}

TEST_CASE ("dsp::KWeighting: a full-scale 1 kHz sine reads -3.01 LUFS at every rate (BS.1770)")
{
    for (const double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const auto k = KWeighting::forSampleRate (fs);
        KWeightingState state;
        const int n = static_cast<int> (fs);
        const auto x = sine (fs, 1000.0, 1.0, 2 * n);
        state.sumOfSquares (k, x.data(), n);                     // settle
        const double sum = state.sumOfSquares (k, x.data() + n, n); // measure, in two calls' worth of state
        // -3.00 at 44.1 / 48 kHz, -3.03 at 192 kHz (the analogue-derived filter's 1 kHz gain
        // drifts slightly with the rate); EBU Tech 3341 allows +-0.1 LU.
        CHECK_NEAR (energyToLufs (sum / n), -3.01, 0.05);
    }
}

TEST_CASE ("dsp::KWeighting: the high-pass removes DC; non-finite input counts as 0; state flushes to 0")
{
    const auto k = KWeighting::forSampleRate (48000.0);
    KWeightingState state;
    std::vector<float> dc (48000, 0.5f);
    state.sumOfSquares (k, dc.data(), 48000);
    const double settled = state.sumOfSquares (k, dc.data(), 4800);
    CHECK (settled / 4800.0 < 1.0e-6); // DC is filtered out

    KWeightingState a, b;
    std::vector<float> clean (64, 0.0f), dirty (64, 0.0f);
    clean[10] = dirty[10] = 0.25f;
    dirty[20] = NAN;
    dirty[30] = INFINITY;
    CHECK (a.sumOfSquares (k, clean.data(), 64) == b.sumOfSquares (k, dirty.data(), 64));

    std::vector<float> silence (480000, 0.0f);
    a.sumOfSquares (k, silence.data(), static_cast<int> (silence.size()));
    CHECK (a.s1 == 0.0 && a.s2 == 0.0 && a.h1 == 0.0 && a.h2 == 0.0);
}

TEST_CASE ("dsp::LoudnessWindow: silence, steady energy, partial fill, unequal ticks")
{
    LoudnessWindow w;
    w.reset (480.0);
    CHECK (std::isinf (w.loudnessOfLast (LoudnessWindow::kMomentaryTicks)));

    // Half the momentary window filled: the rest counts as silence (-3.01 dB).
    const double e = 0.01; // mean energy per sample
    for (int i = 0; i < LoudnessWindow::kMomentaryTicks / 2; ++i)
        w.push (e * 480.0, 480.0);
    CHECK_NEAR (w.loudnessOfLast (LoudnessWindow::kMomentaryTicks), energyToLufs (e) - 3.0103, 1.0e-3);

    // Full: exactly the steady value, for momentary; short-term still mostly silence.
    for (int i = 0; i < LoudnessWindow::kMomentaryTicks; ++i)
        w.push (e * 480.0, 480.0);
    CHECK_NEAR (w.loudnessOfLast (LoudnessWindow::kMomentaryTicks), energyToLufs (e), 1.0e-5);
    CHECK (w.loudnessOfLast (LoudnessWindow::kShortTermTicks) < energyToLufs (e) - 3.0);

    // Ticks of unequal length are averaged by samples, not by ticks.
    w.reset (480.0);
    w.push (1.0 * 100.0, 100.0);  // energy 1 per sample, 100 samples
    w.push (0.0, 300.0);          // silence, 300 samples
    CHECK_NEAR (w.loudnessOfLast (2), energyToLufs (0.25), 1.0e-5);

    // Wraps around the ring without drift.
    w.reset (480.0);
    for (int i = 0; i < 10 * LoudnessWindow::kCapacity + 7; ++i)
        w.push (e * 480.0, 480.0);
    CHECK_NEAR (w.loudnessOfLast (LoudnessWindow::kShortTermTicks), energyToLufs (e), 1.0e-5);
}
