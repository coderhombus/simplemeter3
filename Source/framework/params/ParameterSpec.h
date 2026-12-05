#pragma once

#include <JuceHeader.h>

#include "framework/params/Formats.h"

#include <memory>
#include <span>
#include <variant>
#include <vector>

/**
    Declarative parameter specs. A feature declares its parameters once, as constants; the
    LayoutBuilder turns them into JUCE parameters for the AudioProcessorValueTreeState, and
    ParameterRef / ParameterControls find them again by the same spec.

        inline const fw::params::FloatSpec inputGain {
            .id = "inputGain", .name = "Input Gain",
            .range = fw::params::ranges::linear (-24.0f, 24.0f, 0.01f), .defaultValue = 0.0f,
            .unit = "dB", .format = fw::params::format::decibels(),
            .toProcessing = fw::params::convert::decibelsToGain };

    IDs and version hints are permanent once released: hosts store automation and sessions by
    them. Add a parameter with the current version; never rename or reuse an ID.

    Specs are immutable values, usually function-local statics: read from any thread.
*/
namespace asx::fw::params
{
struct FloatSpec
{
    const char* id = "";
    const char* name = "";
    int version = 1;                     ///< juce::ParameterID version hint
    juce::NormalisableRange<float> range { 0.0f, 1.0f };
    float defaultValue = 0.0f;
    const char* unit = "";               ///< label shown by hosts next to the value
    Format format = format::plain (2);   ///< text shown by hosts and by the plugin's controls
    float (*toProcessing) (float) = nullptr; ///< e.g. dB -> gain; ParameterRef::processed() applies it
    bool automatable = true;
};

struct IntSpec
{
    const char* id = "";
    const char* name = "";
    int version = 1;
    int minimum = 0, maximum = 1;
    int defaultValue = 0;
    const char* unit = "";
    bool automatable = true;
};

struct BoolSpec
{
    const char* id = "";
    const char* name = "";
    int version = 1;
    bool defaultValue = false;
    bool automatable = true;
};

struct ChoiceSpec
{
    const char* id = "";
    const char* name = "";
    int version = 1;
    std::vector<const char*> choices;
    int defaultIndex = 0;
    bool automatable = true;
};

using Spec = std::variant<FloatSpec, IntSpec, BoolSpec, ChoiceSpec>;

const char* idOf (const Spec&) noexcept;

/** The JUCE parameter for a spec (AudioParameterFloat / Int / Bool / Choice). */
std::unique_ptr<juce::RangedAudioParameter> createParameter (const Spec&);

/** Collects specs (checking that IDs are unique) and builds the APVTS layout. */
class LayoutBuilder
{
public:
    LayoutBuilder& add (const Spec& spec);
    LayoutBuilder& add (std::span<const Spec> specs);

    juce::AudioProcessorValueTreeState::ParameterLayout build() const;

    /** IDs added so far, in order (for tests: IDs must never change once released). */
    juce::StringArray ids() const;

private:
    std::vector<Spec> specs;
};

/** Conversions for FloatSpec::toProcessing. */
namespace convert
{
    /** dB to linear gain; -100 dB and below is silence. */
    float decibelsToGain (float db) noexcept;
    /** Percent (0..100) to a 0..1 factor. */
    float percentToFactor (float percent) noexcept;
} // namespace convert
} // namespace asx::fw::params
