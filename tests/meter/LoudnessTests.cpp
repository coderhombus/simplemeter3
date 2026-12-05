#include "framework/TestHarness.h"

#include "meter/dsp/LoudnessMeter.h"
#include "meter/dsp/TruePeakDetector.h"

#include <random>
#include <vector>

using asx::meter::dsp::KWeighting;
using asx::meter::dsp::LoudnessMeter;
using asx::meter::dsp::TruePeakDetector;

namespace
{
constexpr double kPi = 3.14159265358979323846;

/** Feeds `seconds` of a 1 kHz sine at `dbfs` peak level on every channel (EBU test-signal style). */
void feedSine (LoudnessMeter& m, int channels, double fs, double dbfs, double seconds, long& phase, int blockSize = 512)
{
    const double amp = std::pow (10.0, dbfs / 20.0);
    const long total = std::lround (seconds * fs);
    std::vector<std::vector<float>> buf (static_cast<size_t> (channels), std::vector<float> (static_cast<size_t> (blockSize)));
    std::vector<const float*> ptrs (static_cast<size_t> (channels));
    for (long pos = 0; pos < total; pos += blockSize)
    {
        const int n = static_cast<int> (std::min<long> (blockSize, total - pos));
        for (int i = 0; i < n; ++i, ++phase)
        {
            const auto s = static_cast<float> (amp * std::sin (2.0 * kPi * 1000.0 * static_cast<double> (phase) / fs));
            for (int c = 0; c < channels; ++c)
                buf[static_cast<size_t> (c)][static_cast<size_t> (i)] = s;
        }
        for (int c = 0; c < channels; ++c)
            ptrs[static_cast<size_t> (c)] = buf[static_cast<size_t> (c)].data();
        m.process (ptrs.data(), channels, n);
    }
}

LoudnessMeter makeStereo (double fs)
{
    LoudnessMeter m;
    const float w[2] = { 1.0f, 1.0f };
    m.prepare (fs, 2, w);
    return m;
}
} // namespace

TEST_CASE ("Loudness: K-weighting at 48 kHz matches the BS.1770 tables")
{
    const auto k = KWeighting::forSampleRate (48000.0);
    CHECK_NEAR (k.shelfB[0], 1.53512485958697, 1.0e-6);
    CHECK_NEAR (k.shelfB[1], -2.69169618940638, 1.0e-6);
    CHECK_NEAR (k.shelfB[2], 1.19839281085285, 1.0e-6);
    CHECK_NEAR (k.shelfA[1], -1.69065929318241, 1.0e-6);
    CHECK_NEAR (k.shelfA[2], 0.73248077421585, 1.0e-6);
    CHECK_NEAR (k.hpA[1], -1.99004745483398, 1.0e-6);
    CHECK_NEAR (k.hpA[2], 0.99007225036621, 1.0e-6);
}

TEST_CASE ("Loudness: EBU Tech 3341 cases 1 and 2 (stereo 1 kHz, -23 / -33 dBFS) at several rates")
{
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (double level : { -23.0, -33.0 })
        {
            auto m = makeStereo (fs);
            long phase = 0;
            feedSine (m, 2, fs, level, 20.0, phase);
            const auto& r = m.getResults();
            CHECK_NEAR (r.momentary, level, 0.1);
            CHECK_NEAR (r.shortTerm, level, 0.1);
            CHECK_NEAR (r.integrated, level, 0.1);
        }
}

TEST_CASE ("Loudness: EBU Tech 3341 cases 3-5 (gating)")
{
    struct Segment { double db, seconds; };
    const std::vector<std::vector<Segment>> cases {
        { { -36, 10 }, { -23, 60 }, { -36, 10 } },                          // case 3
        { { -72, 10 }, { -36, 10 }, { -23, 60 }, { -36, 10 }, { -72, 10 } }, // case 4
        { { -26, 20 }, { -20, 20.1 }, { -26, 20 } },                        // case 5
    };
    for (const auto& segments : cases)
    {
        auto m = makeStereo (48000.0);
        long phase = 0;
        for (const auto& s : segments)
            feedSine (m, 2, 48000.0, s.db, s.seconds, phase);
        CHECK_NEAR (m.getResults().integrated, -23.0, 0.1);
    }
}

TEST_CASE ("Loudness: EBU Tech 3342 LRA cases 1-4")
{
    struct Segment { double db, seconds; };
    const std::vector<std::pair<std::vector<Segment>, double>> cases {
        { { { -20, 20 }, { -30, 20 } }, 10.0 },
        { { { -20, 20 }, { -15, 20 } }, 5.0 },
        { { { -40, 20 }, { -20, 20 } }, 20.0 },
        { { { -50, 20 }, { -35, 20 }, { -20, 20 }, { -35, 20 }, { -50, 20 } }, 15.0 },
    };
    for (const auto& [segments, expected] : cases)
    {
        auto m = makeStereo (48000.0);
        long phase = 0;
        for (const auto& s : segments)
            feedSine (m, 2, 48000.0, s.db, s.seconds, phase);
        CHECK_NEAR (m.getResults().range, expected, 1.0); // EBU Tech 3342 tolerance +-1 LU
    }
}

TEST_CASE ("Loudness: histogram gating matches an exact block-list reference")
{
    // Random programme: segments of noise at random levels. Reference: all 400 ms blocks kept.
    const double fs = 48000.0;
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    std::uniform_real_distribution<double> level (-60.0, -5.0);

    auto m = makeStereo (fs);
    const auto k = KWeighting::forSampleRate (fs);
    struct Biquad { double b[3], a[3], s1 = 0, s2 = 0; double tick (double x) { const double y = b[0] * x + s1; s1 = b[1] * x - a[1] * y + s2; s2 = b[2] * x - a[2] * y; return y; } };
    Biquad shelf[2], hp[2];
    for (int c = 0; c < 2; ++c)
    {
        std::copy (k.shelfB, k.shelfB + 3, shelf[c].b); std::copy (k.shelfA, k.shelfA + 3, shelf[c].a);
        std::copy (k.hpB, k.hpB + 3, hp[c].b);         std::copy (k.hpA, k.hpA + 3, hp[c].a);
    }
    std::vector<double> sub; // reference 100 ms energies
    double acc = 0.0; int count = 0;

    std::vector<float> l (4800), r (4800);
    for (int seg = 0; seg < 60; ++seg)
    {
        const float amp = static_cast<float> (std::pow (10.0, level (rng) / 20.0));
        for (int blk = 0; blk < 10; ++blk) // 1 s segments
        {
            for (int i = 0; i < 4800; ++i)
            {
                l[static_cast<size_t> (i)] = amp * u (rng);
                r[static_cast<size_t> (i)] = amp * u (rng);
                const double yl = hp[0].tick (shelf[0].tick (l[static_cast<size_t> (i)]));
                const double yr = hp[1].tick (shelf[1].tick (r[static_cast<size_t> (i)]));
                acc += yl * yl + yr * yr;
                if (++count == 4800) { sub.push_back (acc / 4800.0); acc = 0.0; count = 0; }
            }
            const float* p[2] = { l.data(), r.data() };
            m.process (p, 2, 4800);
        }
    }

    std::vector<double> blocks;
    for (size_t i = 3; i < sub.size(); ++i)
        blocks.push_back ((sub[i] + sub[i - 1] + sub[i - 2] + sub[i - 3]) / 4.0);
    double sum = 0; int n = 0;
    for (double z : blocks) if (LoudnessMeter::energyToLufs (z) > -70.0) { sum += z; ++n; }
    const double gate = LoudnessMeter::energyToLufs (sum / n) - 10.0;
    sum = 0; n = 0;
    for (double z : blocks) if (LoudnessMeter::energyToLufs (z) > gate) { sum += z; ++n; }
    const double reference = LoudnessMeter::energyToLufs (sum / n);

    CHECK_NEAR (m.getResults().integrated, reference, 0.05);
}

TEST_CASE ("Loudness: momentary / short-term update every 10 ms and match a sliding reference")
{
    // Reference: K-weighted energy per sample, then the mean over the last 400 ms / 3 s ending at
    // each 10 ms tick. At 44.1 kHz ticks are 441 samples; sub-blocks 4410.
    for (const double fs : { 44100.0, 48000.0 })
    {
        const int tick = static_cast<int> (fs / 100.0);
        auto m = makeStereo (fs);
        const auto k = KWeighting::forSampleRate (fs);
        struct Biquad { double b[3], a[3], s1 = 0, s2 = 0; double run (double x) { const double y = b[0] * x + s1; s1 = b[1] * x - a[1] * y + s2; s2 = b[2] * x - a[2] * y; return y; } };
        Biquad shelf, hp;
        std::copy (k.shelfB, k.shelfB + 3, shelf.b); std::copy (k.shelfA, k.shelfA + 3, shelf.a);
        std::copy (k.hpB, k.hpB + 3, hp.b);         std::copy (k.hpA, k.hpA + 3, hp.a);

        std::mt19937 rng (3);
        std::uniform_real_distribution<float> u (-1.0f, 1.0f);
        std::vector<double> energy; // per sample, both channels (same signal on both)
        std::vector<float> buf (static_cast<size_t> (tick));
        int updates = 0, checked = 0;
        float previousMomentary = LoudnessMeter::kNoValue;
        int changes = 0;
        float maxOnGrid = LoudnessMeter::kNoValue, maxAnyTick = LoudnessMeter::kNoValue;
        for (int t = 0; t < 500; ++t) // 5 s, level changes every 170 ms
        {
            const float amp = 0.02f + 0.3f * static_cast<float> ((t / 17) % 5);
            for (int i = 0; i < tick; ++i)
            {
                buf[static_cast<size_t> (i)] = amp * u (rng);
                const double y = hp.run (shelf.run (buf[static_cast<size_t> (i)]));
                energy.push_back (2.0 * y * y);
            }
            const float* p[2] = { buf.data(), buf.data() };
            updates += m.process (p, 2, tick) ? 1 : 0;

            const auto meanOfLast = [&] (std::size_t n)
            {
                double sum = 0.0;
                for (std::size_t i = energy.size() - n; i < energy.size(); ++i) sum += energy[i];
                return LoudnessMeter::energyToLufs (sum / static_cast<double> (n));
            };
            const auto mWindow = static_cast<std::size_t> (fs * 0.4), sWindow = static_cast<std::size_t> (fs * 3.0);
            if (energy.size() >= sWindow)
            {
                CHECK_NEAR (m.getResults().momentary, meanOfLast (mWindow), 0.01);
                CHECK_NEAR (m.getResults().shortTerm, meanOfLast (sWindow), 0.01);
                ++checked;
            }
            if (m.getResults().momentary != previousMomentary) ++changes;
            if (energy.size() >= static_cast<std::size_t> (fs * 0.4))
            {
                maxAnyTick = std::max (maxAnyTick, m.getResults().momentary);
                if ((t + 1) % 10 == 0)
                    maxOnGrid = std::max (maxOnGrid, m.getResults().momentary);
            }
            previousMomentary = m.getResults().momentary;
        }
        // The maxima are the largest values on the 100 ms grid, not of every tick.
        CHECK_NEAR (m.getResults().momentaryMax, maxOnGrid, 0.001);
        CHECK (maxOnGrid < maxAnyTick);  // the test signal does make the two differ
        CHECK (updates == 500);  // a result every tick
        CHECK (changes > 450);   // and the momentary value actually moves (not only every 100 ms)
        CHECK (checked > 150);
    }
}

TEST_CASE ("Loudness: block size does not change the result; resets; weights; dual mono")
{
    std::vector<float> results;
    for (int bs : { 1, 37, 512, 4096 })
    {
        auto m = makeStereo (48000.0);
        long phase = 0;
        feedSine (m, 2, 48000.0, -20.0, 5.0, phase, bs);
        results.push_back (m.getResults().integrated);
    }
    for (float v : results)
        CHECK_NEAR (v, results.front(), 1.0e-4);

    // Programme reset keeps the windows, clears integrated / range / maxima.
    auto m = makeStereo (48000.0);
    long phase = 0;
    feedSine (m, 2, 48000.0, -10.0, 5.0, phase);
    m.resetProgramme();
    CHECK (std::isinf (m.getResults().integrated));
    CHECK (std::isinf (m.getResults().momentaryMax));
    CHECK_NEAR (m.getResults().momentary, -10.0, 0.1);
    feedSine (m, 2, 48000.0, -30.0, 10.0, phase);
    CHECK_NEAR (m.getResults().integrated, -30.0, 0.1); // the loud audio before the reset doesn't count
    CHECK_NEAR (m.getResults().momentaryMax, -30.0, 0.1); // only windows entirely after the reset count
    CHECK_NEAR (m.getResults().shortTermMax, -30.0, 0.1);
    m.resetAll();
    CHECK (std::isinf (m.getResults().momentary));

    // Surround weight: one channel with G = 1.41 reads +1.5 dB.
    LoudnessMeter s;
    const float w[1] = { 1.41f };
    s.prepare (48000.0, 1, w);
    phase = 0;
    feedSine (s, 1, 48000.0, -20.0, 5.0, phase);
    CHECK_NEAR (s.getResults().integrated, -20.0 - 3.01 + 1.49, 0.1);

    // LFE (G = 0) is excluded.
    LoudnessMeter lfe;
    const float w0[1] = { 0.0f };
    lfe.prepare (48000.0, 1, w0);
    phase = 0;
    feedSine (lfe, 1, 48000.0, -6.0, 2.0, phase);
    CHECK (std::isinf (lfe.getResults().integrated));

    // Mono: BS.1770 literal (-3.01 below stereo), or dual mono (same as stereo).
    LoudnessMeter mono;
    mono.prepare (48000.0, 1, nullptr);
    phase = 0;
    feedSine (mono, 1, 48000.0, -23.0, 5.0, phase);
    CHECK_NEAR (mono.getResults().integrated, -26.01, 0.1);
    mono.setMonoAsDualMono (true);
    mono.resetAll();
    feedSine (mono, 1, 48000.0, -23.0, 5.0, phase);
    CHECK_NEAR (mono.getResults().integrated, -23.0, 0.1);
}

//==============================================================================
namespace
{
float truePeakOf (const std::vector<float>& x, bool scalar = false, int skip = 0)
{
    // `skip`: samples fed but not measured, so an abrupt signal start (a real step, which the
    // interpolation filter legitimately overshoots) doesn't count when testing steady signals.
    TruePeakDetector d;
    const int n = static_cast<int> (x.size());
    if (skip > 0)
        d.process (0, x.data(), skip);
    return scalar ? d.processScalarForTest (0, x.data() + skip, n - skip)
                  : d.process (0, x.data() + skip, n - skip);
}
} // namespace

TEST_CASE ("TruePeak: inter-sample peaks within EBU Tech 3341 tolerance (+0.2 / -0.4 dB)")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        // fs/4 sine at 45 degrees: every sample is at 0.707 of the true peak (-3.01 dB).
        std::vector<float> x (static_cast<size_t> (fs));
        const double amp = 0.5;
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<float> (amp * std::sin (kPi / 2.0 * static_cast<double> (i) + kPi / 4.0));
        float samplePeak = 0.0f;
        for (float v : x) samplePeak = std::max (samplePeak, std::abs (v));
        CHECK_NEAR (20.0 * std::log10 (samplePeak / amp), -3.01, 0.01);

        const double tp = 20.0 * std::log10 (truePeakOf (x, false, 64) / amp);
        CHECK (tp <= 0.2 && tp >= -0.4);
    }

    // Other frequencies and phases (the true peak of a sine is its amplitude).
    std::mt19937 rng (5);
    std::uniform_real_distribution<double> ph (0.0, 2.0 * kPi);
    for (double f : { 997.0, 5000.0, 10000.0, 15000.0, 19000.0 })
        for (int trial = 0; trial < 4; ++trial)
        {
            std::vector<float> x (48000);
            const double p0 = ph (rng);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = static_cast<float> (0.25 * std::sin (2.0 * kPi * f * static_cast<double> (i) / 48000.0 + p0));
            const double tp = 20.0 * std::log10 (truePeakOf (x, false, 64) / 0.25);
            if (! (tp <= 0.2 && tp >= -0.4)) std::printf ("    f=%.0f phase=%.2f tp error %.3f dB\n", f, p0, tp);
            CHECK (tp <= 0.2 && tp >= -0.4);
        }
}

TEST_CASE ("TruePeak: SIMD matches scalar; never below sample peak; block independence; non-finite")
{
    std::mt19937 rng (11);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    std::vector<float> x (20000);
    for (auto& v : x) v = u (rng);

    CHECK_NEAR (truePeakOf (x), truePeakOf (x, true), 1.0e-6);

    float samplePeak = 0.0f;
    for (float v : x) samplePeak = std::max (samplePeak, std::abs (v));
    CHECK (truePeakOf (x) >= samplePeak);

    TruePeakDetector d;
    float blockwise = 0.0f;
    for (size_t pos = 0; pos < x.size(); pos += 37)
        blockwise = std::max (blockwise, d.process (0, x.data() + pos, static_cast<int> (std::min<size_t> (37, x.size() - pos))));
    CHECK (blockwise == truePeakOf (x));

    std::vector<float> bad { 0.1f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), 0.2f };
    CHECK (std::isfinite (truePeakOf (bad)));
    CHECK (d.process (-1, x.data(), 10) == 0.0f);
}
