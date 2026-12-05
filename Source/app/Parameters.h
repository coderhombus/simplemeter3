#pragma once

#include "features/bypass/BypassFeature.h"
#include "features/gain/GainFeature.h"
#include "framework/params/ParameterSpec.h"

#include <array>
#include <span>

/**
    This plugin's automatable parameters: the one list the processor builds its
    AudioProcessorValueTreeState from. Each feature declares its own specs (see
    fw::params::ParameterSpec.h); add a feature's specs here when it joins the chain.

    The order is the order hosts show them in. IDs are permanent once released.
    The meter's options are not parameters: they are non-automatable settings (MeterSettings).
*/
namespace asx::app::params
{
inline std::span<const fw::params::Spec> all()
{
    static const std::array<fw::params::Spec, 3> specs {
        features::gainSpecs::inputGain(),
        features::gainSpecs::outputGain(),
        features::bypassSpecs::pluginBypass(),
    };
    return specs;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    return fw::params::LayoutBuilder().add (all()).build();
}
} // namespace asx::app::params
