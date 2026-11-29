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

/**
    Scale ticks laid out for a meter `heightPx` tall whose labels are `labelHeightPx` tall.

    With a skewed scale, dB per pixel varies a lot along the meter (pow(norm, skew)), so ticks
    at fixed dB steps pile up at one end and leave the other end empty. The layout works in
    screen space instead:
      1. Label the regular step (0 dB first, then multiples of 2*step, then of step) wherever
         the label fits without overlapping, so the familiar grid is kept where there is room.
      2. Fill: while some stretch of the meter is more than two label slots without a label,
         split it with the "nicest" whole-dB value near its middle (0, multiples of 2*step,
         step, step/2, even, any).
    Labels never overlap and are spread over the whole meter at any skew and range. Every
    multiple of the step still gets a tick mark (unlabelled where crowded), unless it would sit
    on top of another mark, so the scale's density stays visible.
*/
inline std::vector<Tick> layoutTicks (const MeterRange& range, float stepDb, float heightPx, float labelHeightPx)
{
    const int step = (std::isfinite (stepDb) && stepDb >= 1.0f) ? static_cast<int> (stepDb) : 1;
    const float minGapPx = std::max (1.0f, labelHeightPx);
    const float slotPx = minGapPx * 1.6f;

    const int lo = static_cast<int> (std::ceil (range.minDb));
    const int hi = static_cast<int> (std::floor (range.maxDb));
    if (hi < lo || ! (heightPx > 0.0f))
        return {};

    auto px = [&] (int db) { return dbToNormalised (static_cast<float> (db), range) * heightPx; };
    auto niceness = [step] (int db)
    {
        if (db == 0)                                       return 6;
        if (db % (step * 2) == 0)                          return 5;
        if (db % step == 0)                                return 4;
        if (step > 1 && db % std::max (1, step / 2) == 0) return 3;
        if (db % 5 == 0)                                   return 2;
        if (db % 2 == 0)                                   return 1;
        return 0;
    };

    std::vector<int> labelled;
    auto fits = [&] (int db)
    {
        const float p = px (db);
        return std::none_of (labelled.begin(), labelled.end(),
                             [&] (int other) { return other == db || std::abs (px (other) - p) < minGapPx; });
    };

    // 1. The regular grid, most important values first.
    std::vector<int> grid;
    for (int db = lo; db <= hi; ++db)
        if (niceness (db) >= 4)
            grid.push_back (db);
    std::stable_sort (grid.begin(), grid.end(), [&] (int a, int b) { return niceness (a) > niceness (b); });
    for (int db : grid)
        if (fits (db))
            labelled.push_back (db);

    // 2. Fill stretches longer than two slots, largest first, by splitting near the middle.
    for (;;)
    {
        std::vector<float> edges { 0.0f, heightPx };
        for (int db : labelled)
            edges.push_back (px (db));
        std::sort (edges.begin(), edges.end());

        int bestDb = 0;
        float bestGap = 0.0f;
        bool found = false;
        for (size_t i = 1; i < edges.size(); ++i)
        {
            const float a = edges[i - 1], b = edges[i], gap = b - a;
            if (gap <= 2.0f * slotPx || gap <= bestGap)
                continue;

            const float middle = 0.5f * (a + b);
            int candidate = 0, candidateScore = -1;
            float candidateDistance = 0.0f;
            for (int db = lo; db <= hi; ++db)
            {
                const float p = px (db);
                const float d = std::abs (p - middle);
                if (d > gap * 0.35f || ! fits (db))
                    continue;
                const int score = niceness (db);
                if (score > candidateScore || (score == candidateScore && d < candidateDistance))
                {
                    candidate = db;
                    candidateScore = score;
                    candidateDistance = d;
                }
            }
            if (candidateScore >= 0)
            {
                bestDb = candidate;
                bestGap = gap;
                found = true;
            }
        }
        if (! found)
            break;
        labelled.push_back (bestDb);
    }

    // Unlabelled marks at the regular step.
    std::vector<std::pair<int, bool>> all; // dB, labelled
    for (int db : labelled)
        all.emplace_back (db, true);
    const int firstMark = static_cast<int> (std::ceil (static_cast<float> (lo) / static_cast<float> (step))) * step;
    for (int db = firstMark; db <= hi; db += step)
        if (std::find (labelled.begin(), labelled.end(), db) == labelled.end())
            all.emplace_back (db, false);
    std::sort (all.begin(), all.end());

    std::vector<Tick> ticks;
    float lastPx = -1.0e9f;
    for (const auto& [db, isLabelled] : all)
    {
        const float p = px (db);
        if (! isLabelled && std::abs (p - lastPx) < 3.0f)
            continue;
        lastPx = p;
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

/** Colour band of a level: 0 = normal, 1 = within 12 dB of full scale, 2 = above 0 dBFS. */
inline int levelBand (float db) noexcept
{
    if (db > 0.0f)   return 2;
    if (db > -12.0f) return 1;
    return 0;
}

} // namespace sm3::dsp
