#pragma once

#include <JuceHeader.h>

#include "framework/params/ParameterSpec.h"

#include <atomic>
#include <cmath>

/**
    Typed, lock-free access to a parameter's current value for the audio thread. bind() once
    (constructor or prepareToPlay, message thread) to cache the APVTS's atomic; get() is then a
    relaxed atomic load: no lookup, no allocation, safe in processBlock.

        fw::params::FloatRef gain;                      // member
        gain.bind (params, specs::inputGain);           // constructor
        const float g = gain.processed();               // processBlock: dB -> gain
*/
namespace asx::fw::params
{
namespace detail
{
    inline std::atomic<float>* rawValue (juce::AudioProcessorValueTreeState& state, const char* id)
    {
        auto* value = state.getRawParameterValue (id);
        jassert (value != nullptr); // the spec was not added to the layout
        return value;
    }
} // namespace detail

class FloatRef
{
public:
    void bind (juce::AudioProcessorValueTreeState& state, const FloatSpec& spec)
    {
        value = detail::rawValue (state, spec.id);
        toProcessing = spec.toProcessing;
    }

    /** The value in the parameter's own units (e.g. dB). */
    float get() const noexcept { return value->load (std::memory_order_relaxed); }

    /** The value converted for processing (FloatSpec::toProcessing; e.g. linear gain). */
    float processed() const noexcept { return toProcessing != nullptr ? toProcessing (get()) : get(); }

private:
    std::atomic<float>* value = nullptr;
    float (*toProcessing) (float) = nullptr;
};

class IntRef
{
public:
    void bind (juce::AudioProcessorValueTreeState& state, const IntSpec& spec) { value = detail::rawValue (state, spec.id); }
    int get() const noexcept { return static_cast<int> (std::lround (value->load (std::memory_order_relaxed))); }

private:
    std::atomic<float>* value = nullptr;
};

class BoolRef
{
public:
    void bind (juce::AudioProcessorValueTreeState& state, const BoolSpec& spec) { value = detail::rawValue (state, spec.id); }
    bool get() const noexcept { return value->load (std::memory_order_relaxed) >= 0.5f; }

private:
    std::atomic<float>* value = nullptr;
};

class ChoiceRef
{
public:
    void bind (juce::AudioProcessorValueTreeState& state, const ChoiceSpec& spec) { value = detail::rawValue (state, spec.id); }
    /** The selected index (the APVTS stores choices as their index). */
    int index() const noexcept { return static_cast<int> (std::lround (value->load (std::memory_order_relaxed))); }

private:
    std::atomic<float>* value = nullptr;
};
} // namespace asx::fw::params
