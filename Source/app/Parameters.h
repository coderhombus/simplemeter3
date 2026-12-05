#pragma once

#include "framework/params/ParameterSpec.h"

#include <span>

/**
    This plugin's automatable parameters: the one list the processor builds its
    AudioProcessorValueTreeState from (see fw::params::ParameterSpec.h for how to declare one).

    Currently none: the meter's options are non-automatable settings (meter/MeterSettings.h).
    The bottom-panel features add theirs here.
*/
namespace asx::app::params
{
inline std::span<const fw::params::Spec> all() noexcept
{
    return {};
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    return fw::params::LayoutBuilder().add (all()).build();
}
} // namespace asx::app::params
