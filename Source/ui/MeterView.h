#pragma once

#include "../ChannelLayout.h"
#include "../PluginConfig.h"
#include "../dsp/MeterScale.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sm3::dsp { class MeterEngine; }
namespace sm3::state { struct MeterSettings; }
struct MeterHoldState;

/**
    Draws one meter with ImPlot: per-channel peak (sample or true peak) and RMS bars, an
    optional loudness bar, hold indicators, summary readouts and optional per-channel readouts.
    Owned by the editor, used only inside its render callback.

    Measurements are read from a MeterEngine (lock-free) and never modified; ballistics, holds
    and scaling only change what is drawn, and are time-based (frame-rate independent).
    No allocation per frame: the scale and labels are rebuilt only when they change.
*/
class MeterView
{
public:
    MeterView (const char* title, bool axisOnRight);

    /** deltaSeconds: time since the previous frame (ImGuiIO::DeltaTime). */
    void draw (sm3::dsp::MeterEngine& meter, MeterHoldState& hold, const sm3::state::MeterSettings& settings,
               float deltaSeconds);

    /** Channel names for the labels; call when the processor's layout generation changes. */
    void setLayout (const sm3::ChannelLayoutInfo& layout);

    /** Width that fits this many channel bars (plus the loudness bar) at a readable size. */
    static float preferredWidth (int numChannels, bool loudnessBar) noexcept;

    /** Clears holds, max readouts and the peak bars' fall (click on the meter, playback reset). */
    void resetHolds (MeterHoldState& hold) noexcept;

private:
    static constexpr int kMaxChannels = sm3::config::kMaxChannels;
    static constexpr int kMaxSlots = kMaxChannels + 1; // channels + loudness bar
    static constexpr int kMaxRows = 8;

    void updateScale (const sm3::state::MeterSettings& settings, float scaleHeightPx, float labelHeightPx);
    void updateAxisLabels (int numChannels, int loudnessSlot, const char* loudnessLabel);
    void drawHoldLine (double x, float normalisedY, unsigned int colour) const;

    std::string plotId;
    bool axisOnRight;

    // Cached scale
    sm3::dsp::MeterRange cachedRange { 0.0f, 0.0f, 0.0f };
    float cachedTickStep = -1.0f;
    float cachedHeightPx = -1.0f;
    float cachedLabelHeightPx = -1.0f;
    std::vector<double> tickPositions;
    std::vector<std::string> tickLabelText;
    std::vector<const char*> tickLabels;

    // Channel labels (layout names); rebuilt when the layout or the loudness bar changes
    std::array<std::array<char, 8>, kMaxChannels> layoutNames {};
    int layoutChannels = 0;
    int labelsBuiltFor = -1;
    int labelsLoudnessSlot = -2;
    std::array<double, kMaxSlots> axisPositions {};
    std::array<const char*, kMaxSlots> axisLabels {};

    // Per-frame data (fixed capacity)
    std::array<float, kMaxSlots> xs {};
    std::array<float, kMaxChannels> peakDb {};
    std::array<float, kMaxChannels> rmsDb {};
    std::array<float, kMaxSlots> peakBars {};
    std::array<float, kMaxSlots> rmsBars {};
    std::array<sm3::dsp::PeakBallistics, kMaxChannels> ballistics {};
    std::array<sm3::dsp::HoldIndicator, kMaxChannels> peakHolds {};
    std::array<sm3::dsp::HoldIndicator, kMaxChannels> rmsHolds {};
    sm3::dsp::HoldIndicator loudnessHold {};
    float loudnessBarDb = sm3::dsp::kFloorDb;
};
