#pragma once

#include "features/channelstrip/ChannelStripParameters.h"
#include "framework/params/ParameterSpec.h"

#include <span>
#include <vector>

/**
    This plugin's automatable parameters: the one list the processor builds its
    AudioProcessorValueTreeState from. The channel strip's come first, then the
    plugin's own (its core's features: add their specs here when they join the core).

    The order is the order hosts show them in. IDs are permanent once released.
    The meter's options are not parameters: they are non-automatable settings (MeterSettings).
*/
namespace asx::app::params
{
inline std::span<const fw::params::Spec> all()
{
    static const std::vector<fw::params::Spec> specs = [] {
        const auto strip = features::channelStripParameters::specs();
        std::vector<fw::params::Spec> v (strip.begin(), strip.end());
        // the core's specs: none yet
        return v;
    }();
    return specs;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    return fw::params::LayoutBuilder().add (all()).build();
}
} // namespace asx::app::params
