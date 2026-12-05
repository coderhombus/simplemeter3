#include "framework/TestHarness.h"

#include "meter/MeterConfig.h"
#include "meter/dsp/MeterScale.h"
#include "meter/MeterSettings.h"

#include <limits>
#include <map>
#include <string>

using namespace asx::meter::dsp;
using asx::meter::MeterSettings;

TEST_CASE ("MeterScale: gainToDb")
{
    CHECK_NEAR (gainToDb (1.0f), 0.0, 1.0e-6);
    CHECK_NEAR (gainToDb (0.5f), -6.0206, 1.0e-3);
    CHECK (gainToDb (0.0f) == kFloorDb);
    CHECK (gainToDb (-1.0f) == kFloorDb);
    CHECK (gainToDb (std::numeric_limits<float>::quiet_NaN()) == kFloorDb);
    CHECK (gainToDb (std::numeric_limits<float>::infinity()) == kFloorDb);
    CHECK (gainToDb (1.0e-9f) == kFloorDb); // below floor clamps
}

TEST_CASE ("MeterScale: dB to screen mapping")
{
    MeterRange r { -48.0f, 6.0f, 1.0f };
    r = r.sanitised();
    CHECK (dbToNormalised (-48.0f, r) == 0.0f);
    CHECK (dbToNormalised (6.0f, r) == 1.0f);
    CHECK (dbToNormalised (-100.0f, r) == 0.0f);
    CHECK (dbToNormalised (20.0f, r) == 1.0f);
    CHECK_NEAR (dbToNormalised (-21.0f, r), 0.5, 1.0e-6);

    r.skew = 2.0f;
    CHECK_NEAR (dbToNormalised (-21.0f, r), 0.25, 1.0e-6);
    CHECK (dbToNormalised (std::numeric_limits<float>::quiet_NaN(), r) == 0.0f);
}

TEST_CASE ("MeterScale: degenerate ranges are made drawable")
{
    // Regression for audit M8: min == max used to divide by zero.
    MeterRange equal { 6.0f, 6.0f, 1.0f };
    auto s = equal.sanitised();
    CHECK (s.span() >= MeterRange::kMinSpanDb);
    CHECK (std::isfinite (dbToNormalised (0.0f, s)));

    MeterRange inverted { 10.0f, -10.0f, 0.0f };
    s = inverted.sanitised();
    CHECK (s.minDb < s.maxDb);
    CHECK (s.skew == MeterRange::kMinSkew);

    MeterRange top { 30.0f, 30.0f, 1.0f };
    s = top.sanitised();
    CHECK (s.maxDb <= MeterRange::kHighestMaxDb);
    CHECK (s.span() >= MeterRange::kMinSpanDb);

    MeterRange nan { std::numeric_limits<float>::quiet_NaN(), 6.0f, 1.0f };
    CHECK (std::isfinite (nan.sanitised().minDb));
}

TEST_CASE ("MeterScale: ticks stay inside the range and match the mapping")
{
    MeterRange r { -48.0f, 6.0f, 1.5f };
    auto ticks = makeTicks (r, 6.0f);
    REQUIRE (ticks.size() == 10);
    CHECK (ticks.front().db == -48.0f);
    CHECK (ticks.back().db == 6.0f);
    CHECK (ticks.front().label == "-48");
    for (auto& t : ticks)
    {
        CHECK (t.db >= r.minDb && t.db <= r.maxDb);
        CHECK (t.position == dbToNormalised (t.db, r)); // bars and scale use one mapping
    }

    // Step that does not divide the range: no tick outside it (used to be drawn at the edge).
    ticks = makeTicks ({ -48.0f, 6.0f, 1.0f }, 5.0f);
    CHECK (ticks.front().db == -45.0f);
    CHECK (ticks.back().db == 5.0f);

    CHECK (! makeTicks (r, 0.0f).empty()); // invalid step clamps to 1 dB
}

TEST_CASE ("MeterScale: readouts show real levels below the scale minimum")
{
    // Regression for audit M7: anything below meterMin used to read -INF.
    char buf[16];
    formatReadout (-60.0f, buf, sizeof (buf));
    CHECK (std::string (buf) == "-60.00");
    formatReadout (0.0f, buf, sizeof (buf));
    CHECK (std::string (buf) == "  0.00");
    formatReadout (kFloorDb, buf, sizeof (buf));
    CHECK (std::string (buf) == "-INF");
    formatReadout (std::numeric_limits<float>::quiet_NaN(), buf, sizeof (buf));
    CHECK (std::string (buf) == "-INF");
    formatReadout (-89.99f, buf, sizeof (buf));
    CHECK (std::string (buf) == "-89.99");
}

TEST_CASE ("MeterScale: ballistics are frame-rate independent")
{
    for (double fps : { 24.0, 30.0, 60.0, 120.0, 144.0, 240.0 })
    {
        PeakBallistics b;
        b.step (0.0f, 0.0f); // instant attack
        CHECK (b.displayedDb == 0.0f);
        const int frames = static_cast<int> (fps); // 1 s
        for (int i = 0; i < frames; ++i)
            b.step (kFloorDb, static_cast<float> (1.0 / fps));
        CHECK_NEAR (b.displayedDb, -PeakBallistics::kDefaultReleaseDbPerSecond, 1.0e-3);
    }

    PeakBallistics b;
    b.step (-10.0f, 0.01f);
    CHECK (b.displayedDb == -10.0f);
    b.step (-5.0f, 0.01f); // louder input wins immediately
    CHECK (b.displayedDb == -5.0f);
    b.step (kFloorDb, 1000.0f); // dt is capped at 1 s
    CHECK_NEAR (b.displayedDb, -5.0 - PeakBallistics::kDefaultReleaseDbPerSecond, 1.0e-4);
    b.step (kFloorDb, -1.0f);
    CHECK (std::isfinite (b.displayedDb));
    for (int i = 0; i < 100; ++i) b.step (kFloorDb, 1.0f);
    CHECK (b.displayedDb == kFloorDb);
}

TEST_CASE ("MeterScale: level bands")
{
    CHECK (levelBand (0.5f) == 2);
    CHECK (levelBand (0.0f) == 1);
    CHECK (levelBand (-11.9f) == 1);
    CHECK (levelBand (-12.0f) == 0);
    CHECK (levelBand (kFloorDb) == 0);
}

TEST_CASE ("Config: supported channel counts")
{
    using asx::meter::isSupportedChannelCount;
    CHECK (! isSupportedChannelCount (0));
    CHECK (isSupportedChannelCount (1));
    CHECK (isSupportedChannelCount (asx::meter::kMaxChannels));
    CHECK (! isSupportedChannelCount (asx::meter::kMaxChannels + 1));
    CHECK (! isSupportedChannelCount (-1));
}

namespace
{
MeterSettings roundTrip (const MeterSettings& in)
{
    std::map<std::string, double, std::less<>> kv;
    for (auto& [k, v] : in.toKeyValues())
        kv[k] = v;
    return MeterSettings::fromKeyValues ([&] (std::string_view key) -> std::optional<double> {
        if (auto it = kv.find (key); it != kv.end()) return it->second;
        return std::nullopt;
    });
}
} // namespace

namespace
{
/** Every setting changed from its default. */
MeterSettings allNonDefault()
{
    MeterSettings s;
    s.rmsWindowMs = 1234.5f;
    s.rmsMode = RmsMode::Exponential;
    s.range = { -60.0f, 12.0f, 2.5f };
    s.tickStepDb = 3.0f;
    s.showTickLabels = false;
    s.scaleTextPercent = 130.0f;
    s.autoHideTabBar = false;
    s.allowKeyboardInput = false;
    s.editorWidth = 1000;
    s.editorHeight = 700;
    s.rmsHistory = asx::meter::dsp::RmsHistory::Millisecond;
    s.truePeakInput = true; s.truePeakOutput = false;
    s.loudnessInput = true; s.loudnessOutput = false;
    s.monoAsDualMono = true;
    s.showPeakReadout = false; s.showRmsReadout = false; s.showMomentary = false; s.showShortTerm = false;
    s.showIntegrated = false; s.showRange = true; s.showLoudnessMax = true;
    s.perChannelReadouts = false; s.showChannelLabels = true;
    s.loudnessBar = asx::meter::LoudnessBar::ShortTerm;
    s.holdSeconds = MeterSettings::kHoldInfinite; s.independentHolds = true;
    s.holdPeak = false; s.holdRms = true; s.holdLoudness = false;
    s.holdPeakSeconds = 0.5f; s.holdRmsSeconds = 10.0f; s.holdLoudnessSeconds = MeterSettings::kHoldInfinite;
    s.resetHoldsOnPlayback = true; s.resetLoudnessOnPlayback = true;
    s.frameRateCap = 30;
    return s;
}
} // namespace

TEST_CASE ("MeterSettings: round trip")
{
    const auto s = allNonDefault();
    CHECK (roundTrip (s) == s);
    CHECK (roundTrip (MeterSettings {}) == MeterSettings {});
    auto integratedBar = MeterSettings {};
    integratedBar.loudnessBar = asx::meter::LoudnessBar::Integrated;
    integratedBar.frameRateCap = 120;
    CHECK (roundTrip (integratedBar) == integratedBar);
}

TEST_CASE ("MeterSettings: per-tab reset and reset all")
{
    using asx::meter::SettingsGroup;
    const auto custom = allNonDefault();
    CHECK (custom != MeterSettings {});

    // Reset all: every meter setting back to default, editor preferences kept.
    auto expected = MeterSettings {};
    expected.autoHideTabBar = custom.autoHideTabBar;
    expected.allowKeyboardInput = custom.allowKeyboardInput;
    expected.editorWidth = custom.editorWidth;
    expected.editorHeight = custom.editorHeight;
    auto all = custom;
    all.resetMeterSettings();
    CHECK (all == expected);

    // Each tab changes something, and only its own settings: resetting the other tabs
    // afterwards completes the full reset, and resetting only the others leaves it untouched.
    const SettingsGroup groups[] = { SettingsGroup::Measurement, SettingsGroup::Readouts, SettingsGroup::Holds,
                                     SettingsGroup::Playback, SettingsGroup::Scale, SettingsGroup::Display };
    for (auto g : groups)
    {
        auto one = custom;
        one.resetGroup (g);
        CHECK (one != custom);
        CHECK (one != expected);

        auto others = custom;
        for (auto h : groups)
            if (h != g)
                others.resetGroup (h);
        CHECK (others != expected);
        others.resetGroup (g);
        CHECK (others == expected);
    }

    auto scale = custom;
    scale.resetGroup (SettingsGroup::Scale);
    CHECK (scale.range == MeterSettings {}.range);
    CHECK (scale.rmsWindowMs == custom.rmsWindowMs);
}

TEST_CASE ("MeterSettings: missing, invalid and out-of-range values")
{
    // Empty state -> defaults.
    auto empty = MeterSettings::fromKeyValues ([] (std::string_view) { return std::optional<double> {}; });
    CHECK (empty == MeterSettings {});

    std::map<std::string, double, std::less<>> kv {
        { "rmsWindowMs", 1.0e9 },
        { "rmsMode", 7.0 },
        { "meterMinDb", 50.0 },
        { "meterMaxDb", std::numeric_limits<double>::quiet_NaN() },
        { "skew", -3.0 },
        { "tickStepDb", 100.0 },
        { "scaleTextPercent", 1000.0 },
        { "editorWidth", 1.0e12 },
        { "editorHeight", 10.0 },
        { "someFutureKey", 1.0 },
    };
    auto s = MeterSettings::fromKeyValues ([&] (std::string_view key) -> std::optional<double> {
        if (auto it = kv.find (key); it != kv.end()) return it->second;
        return std::nullopt;
    });
    CHECK (s.rmsWindowMs == asx::meter::dsp::LevelMeter::kMaxWindowMs);
    CHECK (s.rmsMode == RmsMode::SlidingWindow);
    CHECK (s.range.minDb < s.range.maxDb);
    CHECK (s.range.skew == MeterRange::kMinSkew);
    CHECK (s.tickStepDb == 12.0f);
    CHECK (s.scaleTextPercent == MeterSettings::kMaxScaleTextPercent);
    CHECK (s.editorWidth == MeterSettings {}.editorWidth); // absurd value ignored
    CHECK (s.editorHeight == MeterSettings::kMinEditorHeight);
    CHECK (s == s.sanitised());
}

TEST_CASE ("MeterSettings: defaults, hold times and new options")
{
    const MeterSettings d;
    CHECK (! d.resetLoudnessOnPlayback);   // integrated loudness is never cleared by default
    CHECK (! d.showChannelLabels);
    CHECK (d.truePeakOutput && ! d.truePeakInput);
    CHECK (d.loudnessOutput && ! d.loudnessInput);
    CHECK (d.peakHold() == 2.0f && d.rmsHold() == 0.0f && d.loudnessHold() == 2.0f);

    MeterSettings s;
    s.independentHolds = true;
    s.holdPeakSeconds = 5.0f;
    CHECK (s.peakHold() == 5.0f);
    s.independentHolds = false;
    CHECK (s.peakHold() == 2.0f); // the master time applies again

    CHECK (MeterSettings::nearestHold (2.4f) == 2.0f);
    CHECK (MeterSettings::nearestHold (7.0f) == 5.0f || MeterSettings::nearestHold (7.0f) == 10.0f);
    CHECK (MeterSettings::nearestHold (-3.0f) == MeterSettings::kHoldInfinite);
    CHECK (MeterSettings::nearestHold (std::numeric_limits<float>::quiet_NaN()) == 2.0f);

    std::map<std::string, double, std::less<>> kv { { "frameRateCap", 45.0 }, { "loudnessBar", 9.0 }, { "rmsHistory", 3.0 } };
    auto loaded = MeterSettings::fromKeyValues ([&] (std::string_view key) -> std::optional<double> {
        if (auto it = kv.find (key); it != kv.end()) return it->second;
        return std::nullopt;
    });
    CHECK (loaded.frameRateCap == 0);
    CHECK (loaded.loudnessBar == asx::meter::LoudnessBar::Off);
    CHECK (loaded.rmsHistory == asx::meter::dsp::RmsHistory::Exact);
}

namespace
{
/** Pixel positions of the labelled ticks, sorted. */
std::vector<float> labelPixels (const std::vector<Tick>& ticks, float height)
{
    std::vector<float> px;
    for (const auto& t : ticks)
        if (! t.label.empty())
            px.push_back (t.position * height);
    std::sort (px.begin(), px.end());
    return px;
}
} // namespace

TEST_CASE ("MeterScale: ticks and labels follow the tick step strictly, labels never overlap")
{
    const float labelHeight = 14.0f;
    const MeterRange ranges[] = { { -48.0f, 6.0f, 1.0f }, { -90.0f, 30.0f, 1.0f }, { -20.0f, 0.0f, 1.0f }, { -60.0f, -50.0f, 1.0f } };

    for (auto base : ranges)
        for (float skew : { 0.5f, 0.7f, 1.0f, 2.0f, 4.0f, 10.0f })
            for (float height : { 120.0f, 300.0f, 800.0f })
                for (int step : { 1, 3, 6, 12 })
                {
                    MeterRange r = base;
                    r.skew = skew;
                    r = r.sanitised();
                    const auto ticks = layoutTicks (r, static_cast<float> (step), height, labelHeight);

                    // Every multiple of the step in range is a tick, and nothing else is.
                    std::vector<int> expected;
                    for (int db = static_cast<int> (std::ceil (r.minDb)); db <= static_cast<int> (std::floor (r.maxDb)); ++db)
                        if (db % step == 0)
                            expected.push_back (db);
                    REQUIRE (ticks.size() == expected.size());
                    for (size_t i = 0; i < ticks.size(); ++i)
                    {
                        CHECK (static_cast<int> (ticks[i].db) == expected[i]);
                        CHECK (ticks[i].position == dbToNormalised (ticks[i].db, r)); // same mapping as the bars
                        if (! ticks[i].label.empty())
                            CHECK (ticks[i].label == std::to_string (expected[i]));
                    }

                    // Labels never overlap.
                    const auto px = labelPixels (ticks, height);
                    for (size_t i = 1; i < px.size(); ++i)
                        CHECK (px[i] - px[i - 1] >= labelHeight - 1.0e-3f);

                    // Omitted only when needed: an unlabelled tick always has a label within one label height.
                    for (const auto& t : ticks)
                        if (t.label.empty())
                        {
                            const float p = t.position * height;
                            CHECK (std::any_of (px.begin(), px.end(), [&] (float q) { return std::abs (q - p) < labelHeight; }));
                        }
                }
}

TEST_CASE ("MeterScale: all step labels shown when there is room; 0 dB preferred")
{
    const MeterRange r = MeterRange { -48.0f, 6.0f, 1.0f }.sanitised();
    const auto ticks = layoutTicks (r, 6.0f, 400.0f, 14.0f);
    REQUIRE (ticks.size() == 10);
    for (const auto& t : ticks)
        CHECK (! t.label.empty());

    // Crowded (skew 10): 0 dB keeps its label.
    MeterRange crowded = r;
    crowded.skew = 10.0f;
    bool zeroLabelled = false;
    for (const auto& t : layoutTicks (crowded, 6.0f, 300.0f, 14.0f))
        if (t.db == 0.0f)
            zeroLabelled = ! t.label.empty();
    CHECK (zeroLabelled);
    CHECK (layoutTicks (r, 6.0f, 0.0f, 14.0f).empty());
}

TEST_CASE ("MeterScale: hold indicator timing is frame-rate independent; infinite hold; reset")
{
    for (double fps : { 24.0, 30.0, 60.0, 144.0, 240.0 })
    {
        HoldIndicator h;
        const float dt = static_cast<float> (1.0 / fps);
        h.step (-6.0f, 2.0f, dt); // peak
        double t = 0.0;
        while (t + dt <= 1.999) { h.step (kFloorDb, 2.0f, dt); t += dt; }
        CHECK (h.heldDb == -6.0f); // still held just before 2 s
        // 1 s after the hold ends it has fallen by one second's release, at every frame rate.
        const int frames = static_cast<int> (std::lround ((3.0 - t) * fps));
        for (int i = 0; i < frames; ++i) h.step (kFloorDb, 2.0f, dt);
        CHECK_NEAR (h.heldDb, -6.0 - PeakBallistics::kDefaultReleaseDbPerSecond * (t + frames / fps - 2.0), 0.05);
    }

    HoldIndicator inf;
    inf.step (-3.0f, -1.0f, 0.01f);
    for (int i = 0; i < 1000; ++i) inf.step (kFloorDb, -1.0f, 0.1f);
    CHECK (inf.heldDb == -3.0f);
    inf.step (-1.0f, -1.0f, 0.01f); // a higher value still replaces it
    CHECK (inf.heldDb == -1.0f);
    inf.reset();
    CHECK (inf.heldDb == kFloorDb);

    HoldIndicator follow; // never below the input while falling
    follow.step (0.0f, 0.5f, 0.01f);
    for (int i = 0; i < 300; ++i) follow.step (-10.0f, 0.5f, 0.01f);
    CHECK (follow.heldDb == -10.0f);
}
