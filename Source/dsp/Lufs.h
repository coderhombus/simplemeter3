#pragma once

#include <cmath>
#include <limits>

/**
    Loudness units (ITU-R BS.1770). Shared by the meter and any feature that measures loudness
    (e.g. a loudness-matched bypass). No JUCE.
*/
namespace asx::dsp
{
/** "No measurement yet" for loudness values (LUFS). */
inline constexpr float kNoLoudness = -std::numeric_limits<float>::infinity();

/** Mean K-weighted, channel-weighted energy -> LUFS: -0.691 + 10 log10 (energy); -inf for 0. */
inline double energyToLufs (double energy) noexcept
{
    return energy > 0.0 ? -0.691 + 10.0 * std::log10 (energy) : -std::numeric_limits<double>::infinity();
}
} // namespace asx::dsp
