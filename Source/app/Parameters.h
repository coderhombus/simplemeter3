#pragma once

#include <JuceHeader.h>

/**
    Host-automatable parameters: the single place where they are defined.

    SimpleMeter3 currently has none (the RMS window and display settings are saved,
    non-automatable state: see state/MeterSettings.h). To add one, add an entry to
    `definitions()` and read it with `params.getRawParameterValue (asx::app::params::id::myParam)`
    (an std::atomic<float>*, safe on the audio thread). IDs and version hints must stay stable
    once released: hosts store automation and sessions by them.

        namespace id { inline constexpr const char* gain = "gain"; }

        { id::gain, "Gain", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f, "dB" },
*/
namespace asx::app::params
{
inline constexpr int kVersionHint = 1;

struct FloatDefinition
{
    const char* id;
    const char* name;
    juce::NormalisableRange<float> range;
    float defaultValue;
    const char* label;
};

inline std::vector<FloatDefinition> definitions()
{
    return {};
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : definitions())
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { d.id, kVersionHint }, d.name, d.range, d.defaultValue,
            juce::AudioParameterFloatAttributes().withLabel (d.label)));
    return layout;
}
} // namespace asx::app::params
