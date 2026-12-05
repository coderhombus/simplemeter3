#include "GainFeature.h"

#include "framework/params/Formats.h"
#include "framework/params/Ranges.h"

namespace asx::features
{
namespace gainSpecs
{
    namespace
    {
        fw::params::FloatSpec make (const char* id, const char* name)
        {
            return { .id = id, .name = name, .version = 1,
                     .range = fw::params::ranges::linear (-24.0f, 24.0f, 0.1f), .defaultValue = 0.0f,
                     .unit = "dB", .format = fw::params::format::decibels (1),
                     .toProcessing = fw::params::convert::decibelsToGain };
        }
    } // namespace

    const fw::params::FloatSpec& inputGain()
    {
        static const auto spec = make ("inputGain", "Input Gain");
        return spec;
    }

    const fw::params::FloatSpec& outputGain()
    {
        static const auto spec = make ("outputGain", "Output Gain");
        return spec;
    }
} // namespace gainSpecs

void GainFeature::prepare (const fw::ProcessSpec& spec)
{
    smoothed.reset (spec.sampleRate, 0.02);
    smoothed.setCurrentAndTargetValue (gain.processed());
}

void GainFeature::process (fw::ProcessContext& context) noexcept
{
    smoothed.setTargetValue (gain.processed());
    if (! smoothed.isSmoothing() && smoothed.getTargetValue() == 1.0f)
        return;
    context.audio.multiplyBy (smoothed); // advances the smoother once per sample, for all channels
}
} // namespace asx::features
