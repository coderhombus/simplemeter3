#include "TestHarness.h"

#include "PluginConfig.h"
#include "dsp/MeterScale.h"
#include "state/MeterSettings.h"

#include <limits>
#include <map>
#include <string>

using namespace sm3::dsp;
using sm3::state::MeterSettings;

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
    using sm3::config::isSupportedChannelCount;
    CHECK (! isSupportedChannelCount (0));
    CHECK (isSupportedChannelCount (1));
    CHECK (isSupportedChannelCount (sm3::config::kMaxChannels));
    CHECK (! isSupportedChannelCount (sm3::config::kMaxChannels + 1));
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

TEST_CASE ("MeterSettings: round trip")
{
    MeterSettings s;
    s.rmsWindowMs = 1234.5f;
    s.rmsMode = RmsMode::Exponential;
    s.range = { -60.0f, 12.0f, 2.5f };
    s.tickStepDb = 3.0f;
    s.showTickLabels = false;
    s.autoHideTabBar = false;
    s.allowKeyboardInput = false;
    s.editorWidth = 1000;
    s.editorHeight = 700;
    CHECK (roundTrip (s) == s);
    CHECK (roundTrip (MeterSettings {}) == MeterSettings {});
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
        { "editorWidth", 1.0e12 },
        { "editorHeight", 10.0 },
        { "someFutureKey", 1.0 },
    };
    auto s = MeterSettings::fromKeyValues ([&] (std::string_view key) -> std::optional<double> {
        if (auto it = kv.find (key); it != kv.end()) return it->second;
        return std::nullopt;
    });
    CHECK (s.rmsWindowMs == sm3::dsp::LevelMeter::kMaxWindowMs);
    CHECK (s.rmsMode == RmsMode::SlidingWindow);
    CHECK (s.range.minDb < s.range.maxDb);
    CHECK (s.range.skew == MeterRange::kMinSkew);
    CHECK (s.tickStepDb == 12.0f);
    CHECK (s.editorWidth == MeterSettings {}.editorWidth); // absurd value ignored
    CHECK (s.editorHeight == MeterSettings::kMinEditorHeight);
    CHECK (s == s.sanitised());
}
