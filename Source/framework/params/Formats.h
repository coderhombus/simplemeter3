#pragma once

#include <JuceHeader.h>

#include <functional>

/**
    Value <-> text conversions for float parameters. They become the parameter's
    stringFromValue / valueFromString functions, so the host, the plugin's own controls and
    typed entry all show and parse the same text.

    Threads: the functions are pure (no shared state); JUCE and hosts call them from any
    non-audio thread (message thread, host threads, the render thread through the controls).
*/
namespace asx::fw::params
{
struct Format
{
    std::function<juce::String (float value, int maximumLength)> toText;
    std::function<float (const juce::String& text)> fromText;
};

namespace format
{
    /** "12.5 ms"; parses the number, ignoring the unit. */
    Format plain (int decimals, const char* unit = "");

    /** "-6.0 dB"; at or below `minusInfinityDb`: "-inf dB" (parsed back to minusInfinityDb). */
    Format decibels (int decimals = 1, float minusInfinityDb = -100.0f);

    /** "440 Hz", "1.50 kHz"; parses "1.5k", "1.5 kHz", "1500". */
    Format frequency();

    /** For values already in percent (0..100): "50 %". */
    Format percent (int decimals = 0);
} // namespace format
} // namespace asx::fw::params
