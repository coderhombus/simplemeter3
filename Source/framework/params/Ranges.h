#pragma once

#include <JuceHeader.h>

/**
    Factories for juce::NormalisableRange<float>, the mapping between a parameter's value and
    its normalised 0..1 position (what hosts automate and what controls move). JUCE does the
    work; these only name the common shapes.

    Logarithmic ranges take no base: position = log(v / start) / log(end / start) for any base,
    so the base never changes the mapping. Steps such as octaves or decades belong in the
    interval and in the text format, where they do make a difference.
*/
namespace asx::fw::params::ranges
{
/** Evenly spaced values; interval 0 = continuous. */
juce::NormalisableRange<float> linear (float start, float end, float interval = 0.0f);

/** JUCE's power-law skew; `centre` is the value at the middle of the control. */
juce::NormalisableRange<float> skewedForCentre (float start, float end, float centre, float interval = 0.0f);

/** JUCE's power-law skew with an explicit factor (<1: more resolution at the start);
    symmetric skews around the middle of the range (e.g. for pan). */
juce::NormalisableRange<float> skewed (float start, float end, float skew, bool symmetric = false, float interval = 0.0f);

/** Equal ratios get equal travel (frequency, time). start must be > 0. interval > 0 snaps the
    value to multiples of it. */
juce::NormalisableRange<float> logarithmic (float start, float end, float interval = 0.0f);

/** Any monotonic mapping. from0to1 / to0to1 take (start, end, value); snap may be empty. */
juce::NormalisableRange<float> custom (float start, float end,
                                       juce::NormalisableRange<float>::ValueRemapFunction from0to1,
                                       juce::NormalisableRange<float>::ValueRemapFunction to0to1,
                                       juce::NormalisableRange<float>::ValueRemapFunction snap = {});
} // namespace asx::fw::params::ranges
