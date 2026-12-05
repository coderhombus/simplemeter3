#include "Formats.h"

namespace asx::fw::params::format
{
namespace
{
juce::String withUnit (float value, int decimals, const char* unit)
{
    auto text = juce::String (value, decimals);
    if (text.startsWithChar ('-') && text.getFloatValue() == 0.0f)
        text = text.substring (1); // no "-0.0"
    return (unit != nullptr && *unit != 0) ? text + " " + unit : text;
}

float leadingNumber (const juce::String& text)
{
    return text.trim().getFloatValue(); // stops at the first character that isn't part of a number
}
} // namespace

Format plain (int decimals, const char* unit)
{
    return { [decimals, unit] (float v, int) { return withUnit (v, decimals, unit); },
             [] (const juce::String& t) { return leadingNumber (t); } };
}

Format decibels (int decimals, float minusInfinityDb)
{
    return { [decimals, minusInfinityDb] (float v, int) {
                 return v <= minusInfinityDb ? juce::String ("-inf dB") : withUnit (v, decimals, "dB");
             },
             [minusInfinityDb] (const juce::String& t) {
                 const auto s = t.trim().toLowerCase();
                 if (s.startsWith ("-inf") || s.startsWith ("inf"))
                     return minusInfinityDb;
                 return leadingNumber (s);
             } };
}

Format frequency()
{
    return { [] (float v, int) {
                 return v < 1000.0f ? withUnit (v, v < 100.0f ? 1 : 0, "Hz") : withUnit (v / 1000.0f, 2, "kHz");
             },
             [] (const juce::String& t) {
                 const auto s = t.trim().toLowerCase();
                 const float number = leadingNumber (s);
                 return s.containsChar ('k') ? number * 1000.0f : number;
             } };
}

Format percent (int decimals)
{
    return plain (decimals, "%");
}
} // namespace asx::fw::params::format
