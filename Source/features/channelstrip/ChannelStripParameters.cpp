#include "ChannelStripParameters.h"

#include "features/bypass/BypassFeature.h"
#include "features/gain/GainFeature.h"

#include <array>

namespace asx::features::channelStripParameters
{
std::span<const fw::params::Spec> specs()
{
    static const std::array<fw::params::Spec, 3> all {
        gainSpecs::inputGain(),
        gainSpecs::outputGain(),
        bypassSpecs::pluginBypass(),
    };
    return all;
}
} // namespace asx::features::channelStripParameters
