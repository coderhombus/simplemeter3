#pragma once

#include "framework/params/ParameterSpec.h"

#include <span>

/**
    The channel strip's parameters: their IDs (for the UI) and specs (for the processor's
    parameter layout), in the order hosts show them. The UI includes only this header, never
    the strip's processing. IDs are permanent once released.
*/
namespace asx::features::channelStripParameters
{
inline constexpr const char* inputGain = "inputGain";
inline constexpr const char* outputGain = "outputGain";
inline constexpr const char* pluginBypass = "pluginBypass";

/** Every spec of the strip, in host order. */
std::span<const fw::params::Spec> specs();
} // namespace asx::features::channelStripParameters
