#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

/**
    Pure functions for presenting levels: dB conversion, the meter's dB -> screen mapping,
    tick generation, readout text and time-based ballistics. No JUCE, no ImGui.

    Everything here works in dB. Measured values are never modified; mapping and
    ballistics only decide how they are drawn.
*/
namespace sm3::dsp
{

/** Lowest level the meter reports. Anything below (or non-finite / zero) reads "-INF". */
inline constexpr float kFloorDb = -90.0f;

inline float gainToDb (float gain, float floorDb = kFloorDb) noexcept
{
    if (! std::isfinite (gain) || gain <= 0.0f)
        return floorDb;
    return std::max (floorDb, 20.0f * std::log10 (gain));
}

/** Visible dB range and the perceptual skew of the meter. */
struct MeterRange
{
    static constexpr float kLowestMinDb   = -90.0f;
    static constexpr float kHighestMaxDb  = 30.0f;
    static constexpr float kMinSpanDb     = 1.0f;
    static constexpr float kMinSkew       = 0.5f;
    static constexpr float kMaxSkew       = 10.0f;

    float minDb = -48.0f;
    float maxDb = 6.0f;
    float skew  = 1.0f;

    /** Returns a range that is always drawable: finite, min < max by at least kMinSpanDb. */
    MeterRange sanitised() const noexcept
    {
        MeterRange r = *this;
        if (! std::isfinite (r.minDb)) r.minDb = -48.0f;
        if (! std::isfinite (r.maxDb)) r.maxDb = 6.0f;
        if (! std::isfinite (r.skew))  r.skew  = 1.0f;

        r.minDb = std::clamp (r.minDb, kLowestMinDb, kHighestMaxDb - kMinSpanDb);
        r.maxDb = std::clamp (r.maxDb, r.minDb + kMinSpanDb, kHighestMaxDb);
        r.skew  = std::clamp (r.skew, kMinSkew, kMaxSkew);
        return r;
    }

    float span() const noexcept { return maxDb - minDb; }

    bool operator== (const MeterRange&) const = default;
};

/** dB -> [0, 1] screen position. Same mapping as the original meter: clamp, then pow(norm, skew).
    Requires a sanitised range. */
inline float dbToNormalised (float db, const MeterRange& range) noexcept
{
    if (! std::isfinite (db))
        return 0.0f;
    const float norm = std::clamp ((db - range.minDb) / range.span(), 0.0f, 1.0f);
    return std::pow (norm, range.skew);
}

/** Converts a dB distance into the unskewed normalised distance (used for text spacing). */
inline float dbSpanToNormalised (float dbSpan, const MeterRange& range) noexcept
{
    return dbSpan / range.span();
}

struct Tick
{
    float db = 0.0f;
    float position = 0.0f; ///< normalised, skew applied
    std::string label;
};

/** Ticks at every multiple of stepDb inside [minDb, maxDb] (inclusive). */
inline std::vector<Tick> makeTicks (const MeterRange& range, float stepDb)
{
    std::vector<Tick> ticks;
    if (! std::isfinite (stepDb) || stepDb < 1.0f)
        stepDb = 1.0f;

    const int step  = static_cast<int> (stepDb);
    const int first = static_cast<int> (std::ceil (range.minDb / static_cast<float> (step))) * step;

    for (int t = first; static_cast<float> (t) <= range.maxDb + 1.0e-3f; t += step)
        ticks.push_back ({ static_cast<float> (t), dbToNormalised (static_cast<float> (t), range), std::to_string (t) });

    return ticks;
}

/** "-12.34", or "-INF" at or below the floor. Writes into a caller buffer (no allocation). */
inline void formatReadout (float db, char* buffer, std::size_t size) noexcept
{
    if (size == 0)
        return;
    if (! std::isfinite (db) || db <= kFloorDb)
        std::snprintf (buffer, size, "-INF");
    else
        std::snprintf (buffer, size, "%6.2f", static_cast<double> (db));
}

/** Text width reference used for the readout click area. */
inline constexpr const char* kWidestReadout = "-90.00";

/**
    Peak bar ballistics: instant attack, linear release in dB per second.
    Time-based, so the trajectory is the same at any GUI frame rate.
    Default release: IEC 60268-10 Type I return time (20 dB in 1.7 s).
*/
struct PeakBallistics
{
    static constexpr float kDefaultReleaseDbPerSecond = 20.0f / 1.7f;

    float releaseDbPerSecond = kDefaultReleaseDbPerSecond;
    float displayedDb = kFloorDb;

    float step (float inputDb, float deltaSeconds) noexcept
    {
        if (! std::isfinite (inputDb))
            inputDb = kFloorDb;
        if (! std::isfinite (deltaSeconds) || deltaSeconds < 0.0f)
            deltaSeconds = 0.0f;
        deltaSeconds = std::min (deltaSeconds, 1.0f); // a stalled UI should not snap the bar

        const float released = displayedDb - releaseDbPerSecond * deltaSeconds;
        displayedDb = std::max ({ inputDb, released, kFloorDb });
        return displayedDb;
    }

    void reset() noexcept { displayedDb = kFloorDb; }
};

/** Colour band of a level: 0 = normal, 1 = within 12 dB of full scale, 2 = above 0 dBFS. */
inline int levelBand (float db) noexcept
{
    if (db > 0.0f)   return 2;
    if (db > -12.0f) return 1;
    return 0;
}

} // namespace sm3::dsp
