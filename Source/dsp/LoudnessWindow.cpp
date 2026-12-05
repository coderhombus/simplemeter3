#include "LoudnessWindow.h"

#include "dsp/Lufs.h"

#include <algorithm>

namespace asx::dsp
{
void LoudnessWindow::reset (double nominalTickSamples) noexcept
{
    ring.fill (Tick { 0.0, nominalTickSamples });
    position = 0;
}

void LoudnessWindow::push (double energy, double samples) noexcept
{
    ring[static_cast<std::size_t> (position)] = Tick { energy, samples };
    position = (position + 1) % kCapacity;
}

float LoudnessWindow::loudnessOfLast (int ticks) const noexcept
{
    ticks = std::clamp (ticks, 1, kCapacity);
    double energy = 0.0, samples = 0.0;
    for (int i = 1; i <= ticks; ++i) // newest first
    {
        const auto& t = ring[static_cast<std::size_t> ((position - i + kCapacity) % kCapacity)];
        energy += t.energy;
        samples += t.samples;
    }
    return static_cast<float> (energyToLufs (samples > 0.0 ? energy / samples : 0.0));
}
} // namespace asx::dsp
