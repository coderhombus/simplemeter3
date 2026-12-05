#include "Ranges.h"

#include <cmath>

namespace asx::fw::params::ranges
{
juce::NormalisableRange<float> linear (float start, float end, float interval)
{
    return { start, end, interval };
}

juce::NormalisableRange<float> skewedForCentre (float start, float end, float centre, float interval)
{
    juce::NormalisableRange<float> range { start, end, interval };
    range.setSkewForCentre (centre);
    return range;
}

juce::NormalisableRange<float> skewed (float start, float end, float skew, bool symmetric, float interval)
{
    return { start, end, interval, skew, symmetric };
}

juce::NormalisableRange<float> logarithmic (float start, float end, float interval)
{
    jassert (start > 0.0f && end > start);

    auto from0to1 = [] (float s, float e, float x) { return s * std::pow (e / s, juce::jlimit (0.0f, 1.0f, x)); };
    auto to0to1 = [] (float s, float e, float v) { return juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (v, s) / s) / std::log (e / s)); };

    juce::NormalisableRange<float>::ValueRemapFunction snap;
    if (interval > 0.0f)
        snap = [interval] (float s, float e, float v) { return juce::jlimit (s, e, s + std::round ((v - s) / interval) * interval); };

    auto range = custom (start, end, std::move (from0to1), std::move (to0to1), std::move (snap));
    range.interval = interval;
    return range;
}

juce::NormalisableRange<float> custom (float start, float end,
                                       juce::NormalisableRange<float>::ValueRemapFunction from0to1,
                                       juce::NormalisableRange<float>::ValueRemapFunction to0to1,
                                       juce::NormalisableRange<float>::ValueRemapFunction snap)
{
    return { start, end, std::move (from0to1), std::move (to0to1), std::move (snap) };
}
} // namespace asx::fw::params::ranges
