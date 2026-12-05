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

    Header-only on purpose: small value types and inline helpers called per bar and per frame.
    Threads: pure functions, and value types owned by their user (MeterView, render thread).
*/
namespace asx::meter::dsp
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

/**
    Scale ticks for a meter `heightPx` tall whose labels are `labelHeightPx` tall.

    The tick step is the single source of truth: ticks (and labels) are only ever placed at
    multiples of stepDb. With a skewed scale the dB-per-pixel density varies a lot along the
    meter (pow(norm, skew)), so where ticks are too close for their labels, some labels are
    omitted to keep the rest readable; the ticks themselves are kept. Labels are chosen in
    order of importance (0 dB, then multiples of 2*step, then the rest), each only if it
    doesn't overlap a label already placed. Nothing is ever added between steps.
*/
inline std::vector<Tick> layoutTicks (const MeterRange& range, float stepDb, float heightPx, float labelHeightPx)
{
    const int step = (std::isfinite (stepDb) && stepDb >= 1.0f) ? static_cast<int> (stepDb) : 1;
    const float minGapPx = std::max (1.0f, labelHeightPx);

    const int lo = static_cast<int> (std::ceil (range.minDb));
    const int hi = static_cast<int> (std::floor (range.maxDb));
    if (hi < lo || ! (heightPx > 0.0f))
        return {};

    auto px = [&] (int db) { return dbToNormalised (static_cast<float> (db), range) * heightPx; };

    std::vector<int> steps;
    const int first = static_cast<int> (std::ceil (static_cast<float> (lo) / static_cast<float> (step))) * step;
    for (int db = first; db <= hi; db += step)
        steps.push_back (db);

    auto importance = [step] (int db) { return db == 0 ? 2 : (db % (step * 2) == 0 ? 1 : 0); };
    std::vector<int> order = steps;
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return importance (a) > importance (b); });

    std::vector<int> labelled;
    for (int db : order)
    {
        const float p = px (db);
        const bool overlaps = std::any_of (labelled.begin(), labelled.end(),
                                           [&] (int other) { return std::abs (px (other) - p) < minGapPx; });
        if (! overlaps)
            labelled.push_back (db);
    }

    std::vector<Tick> ticks;
    ticks.reserve (steps.size());
    for (int db : steps)
    {
        const bool isLabelled = std::find (labelled.begin(), labelled.end(), db) != labelled.end();
        ticks.push_back ({ static_cast<float> (db), dbToNormalised (static_cast<float> (db), range),
                           isLabelled ? std::to_string (db) : std::string() });
    }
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

/**
    Hold indicator: follows rises immediately, holds the maximum for `holdSeconds`, then falls at
    the release rate (dB per second) until it meets the input again. holdSeconds < 0 holds until
    reset(). Time-based, so the hold and fall times are the same at any GUI frame rate.
    Feed it maxima taken since the previous frame so no peak between frames is missed.
*/
struct HoldIndicator
{
    float releaseDbPerSecond = PeakBallistics::kDefaultReleaseDbPerSecond;
    float heldDb = kFloorDb;
    float holdRemaining = 0.0f;

    float step (float inputDb, float holdSeconds, float deltaSeconds) noexcept
    {
        if (! std::isfinite (inputDb))
            inputDb = kFloorDb;
        if (! std::isfinite (deltaSeconds) || deltaSeconds < 0.0f)
            deltaSeconds = 0.0f;
        deltaSeconds = std::min (deltaSeconds, 1.0f);

        if (inputDb >= heldDb)
        {
            heldDb = inputDb;
            holdRemaining = holdSeconds;
            return heldDb;
        }
        if (holdSeconds < 0.0f) // infinite
            return heldDb;

        // Spend the remaining hold time first, then fall for the rest of this frame.
        const float holdUsed = std::min (holdRemaining, deltaSeconds);
        holdRemaining -= holdUsed;
        const float fallTime = deltaSeconds - holdUsed;
        if (fallTime > 0.0f)
            heldDb = std::max ({ inputDb, heldDb - releaseDbPerSecond * fallTime, kFloorDb });
        return heldDb;
    }

    void reset() noexcept
    {
        heldDb = kFloorDb;
        holdRemaining = 0.0f;
    }
};

/** Colour band of a level: 0 = normal, 1 = within 12 dB of full scale, 2 = above 0 dBFS. */
inline int levelBand (float db) noexcept
{
    if (db > 0.0f)   return 2;
    if (db > -12.0f) return 1;
    return 0;
}

} // namespace asx::meter::dsp
