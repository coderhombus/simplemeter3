#pragma once

#include <array>

/**
    Sliding-window loudness (ITU-R BS.1770 momentary and short-term) from a stream of "ticks":
    short runs of audio (about 10 ms) each given as their K-weighted, channel-weighted energy
    sum and sample count. One window serves both lengths: momentary is the last 400 ms
    (kMomentaryTicks), short-term the last 3 s (kShortTermTicks). The window is rectangular and
    ungated; samples, not ticks, are averaged, so ticks of unequal length are exact.

    Typical use (see meter::dsp::LoudnessMeter, which also derives integrated loudness and LRA):

        window.reset (sampleRate * 0.01);                // prepare / reset: silence
        window.push (tickEnergy, tickSamples);           // audio thread, every ~10 ms
        const float m = window.loudnessOfLast (dsp::LoudnessWindow::kMomentaryTicks);

    Threads and lifetime: all calls on one thread (the audio thread). No allocation (fixed
    capacity); a plain member of its user (e.g. meter::dsp::LoudnessMeter).
*/
namespace asx::dsp
{
class LoudnessWindow
{
public:
    static constexpr int kTicksPer100ms = 10;
    static constexpr int kMomentaryTicks = 4 * kTicksPer100ms;   // 400 ms
    static constexpr int kShortTermTicks = 30 * kTicksPer100ms;  // 3 s
    static constexpr int kCapacity = kShortTermTicks;

    /** Fills the window with silence of `nominalTickSamples` per tick, so loudness before the
        window has filled counts the missing part as silence (BS.1770 / EBU 3341). */
    void reset (double nominalTickSamples) noexcept;

    /** Adds one tick: its energy (sum over samples of the weighted squared signal) and length. */
    void push (double energy, double samples) noexcept;

    /** Loudness (LUFS) of the newest `ticks` ticks (1..kCapacity); -inf for silence. */
    float loudnessOfLast (int ticks) const noexcept;

private:
    struct Tick
    {
        double energy = 0.0;
        double samples = 0.0;
    };
    std::array<Tick, kCapacity> ring {};
    int position = 0; // where the next tick goes
};
} // namespace asx::dsp
