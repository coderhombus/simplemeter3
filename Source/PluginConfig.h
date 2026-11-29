#pragma once

// Project-wide compile-time configuration. Plain C++ (no JUCE) so it can be
// used from the engine-independent code in dsp/ and state/ and from the tests.

namespace sm3::config
{
/** Largest channel count per bus that the plugin accepts and meters.
    Buffers and the audio -> UI atomics are sized from this, so raising it is the
    only change needed for multichannel support (memory: see dsp/LevelMeter.h). */
inline constexpr int kMaxChannels = 64;

/** A main bus is supported when it is enabled and not wider than kMaxChannels. */
constexpr bool isSupportedChannelCount (int numChannels) noexcept
{
    return numChannels >= 1 && numChannels <= kMaxChannels;
}
} // namespace sm3::config
