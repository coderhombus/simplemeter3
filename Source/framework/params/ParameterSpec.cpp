#include "ParameterSpec.h"

#include <cmath>

namespace asx::fw::params
{
namespace
{
template <class... Ts> struct Overloaded : Ts... { using Ts::operator()...; };
} // namespace

const char* idOf (const Spec& spec) noexcept
{
    return std::visit ([] (const auto& s) { return s.id; }, spec);
}

std::unique_ptr<juce::RangedAudioParameter> createParameter (const Spec& spec)
{
    return std::visit (Overloaded {
        [] (const FloatSpec& s) -> std::unique_ptr<juce::RangedAudioParameter>
        {
            auto attributes = juce::AudioParameterFloatAttributes().withLabel (s.unit).withAutomatable (s.automatable);
            if (s.format.toText)
                attributes = attributes.withStringFromValueFunction (s.format.toText);
            if (s.format.fromText)
                attributes = attributes.withValueFromStringFunction (s.format.fromText);
            return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { s.id, s.version }, s.name,
                                                                s.range, s.defaultValue, attributes);
        },
        [] (const IntSpec& s) -> std::unique_ptr<juce::RangedAudioParameter>
        {
            return std::make_unique<juce::AudioParameterInt> (juce::ParameterID { s.id, s.version }, s.name,
                                                              s.minimum, s.maximum, s.defaultValue,
                                                              juce::AudioParameterIntAttributes().withLabel (s.unit).withAutomatable (s.automatable));
        },
        [] (const BoolSpec& s) -> std::unique_ptr<juce::RangedAudioParameter>
        {
            return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { s.id, s.version }, s.name, s.defaultValue,
                                                               juce::AudioParameterBoolAttributes().withAutomatable (s.automatable));
        },
        [] (const ChoiceSpec& s) -> std::unique_ptr<juce::RangedAudioParameter>
        {
            juce::StringArray choices;
            for (const char* c : s.choices)
                choices.add (c);
            return std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { s.id, s.version }, s.name, choices, s.defaultIndex,
                                                                 juce::AudioParameterChoiceAttributes().withAutomatable (s.automatable));
        },
    }, spec);
}

//==============================================================================
LayoutBuilder& LayoutBuilder::add (const Spec& spec)
{
    // Every ID must be unique: the APVTS would assert later, without saying which one.
    jassert (! ids().contains (idOf (spec)));
    specs.push_back (spec);
    return *this;
}

LayoutBuilder& LayoutBuilder::add (std::span<const Spec> toAdd)
{
    for (const auto& spec : toAdd)
        add (spec);
    return *this;
}

juce::AudioProcessorValueTreeState::ParameterLayout LayoutBuilder::build() const
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& spec : specs)
        layout.add (createParameter (spec));
    return layout;
}

juce::StringArray LayoutBuilder::ids() const
{
    juce::StringArray result;
    for (const auto& spec : specs)
        result.add (idOf (spec));
    return result;
}

//==============================================================================
namespace convert
{
    float decibelsToGain (float db) noexcept
    {
        return db <= -100.0f ? 0.0f : std::pow (10.0f, db * 0.05f);
    }

    float percentToFactor (float percent) noexcept
    {
        return percent * 0.01f;
    }
} // namespace convert
} // namespace asx::fw::params
