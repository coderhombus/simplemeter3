#include "BypassFeature.h"

namespace asx::features
{
namespace bypassSpecs
{
    const fw::params::BoolSpec& pluginBypass()
    {
        static const fw::params::BoolSpec spec { .id = "pluginBypass", .name = "Plugin Bypass", .version = 1, .defaultValue = false };
        return spec;
    }
} // namespace bypassSpecs

void BypassFeature::prepare (const fw::ProcessSpec& spec)
{
    dryAmount.reset (spec.sampleRate, 0.01);
    dryAmount.setCurrentAndTargetValue (bypass.get() ? 1.0f : 0.0f);
}

void BypassFeature::process (fw::ProcessContext& context) noexcept
{
    dryAmount.setTargetValue (bypass.get() ? 1.0f : 0.0f);
    if (! dryAmount.isSmoothing())
    {
        if (dryAmount.getTargetValue() == 1.0f)
            context.audio.copyFrom (context.dry);
        return;
    }

    const auto numChannels = context.audio.getNumChannels();
    for (size_t i = 0; i < context.audio.getNumSamples(); ++i)
    {
        const float d = dryAmount.getNextValue();
        for (size_t ch = 0; ch < numChannels; ++ch)
        {
            float& s = context.audio.getChannelPointer (ch)[i];
            s += d * (context.dry.getChannelPointer (ch)[i] - s);
        }
    }
}
} // namespace asx::features
