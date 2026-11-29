#pragma once

#include "../PluginConfig.h"
#include "../dsp/MeterScale.h"

#include <array>
#include <string>
#include <vector>

namespace sm3::dsp { class LevelMeter; }
namespace sm3::state { struct MeterSettings; }
struct MeterHoldState;

/**
    Draws one peak + RMS bar meter with ImPlot. Owned by the editor and used only on its
    OpenGL render thread. Reads measurements from a LevelMeter (lock-free) and never
    modifies them: ballistics and scaling only affect what is drawn.

    No allocation per frame: the scale (ticks, labels) is rebuilt only when the range or
    tick step changes.
*/
class MeterView
{
public:
    MeterView (const char* title, bool axisOnRight);

    /** deltaSeconds: time since the previous frame (ImGuiIO::DeltaTime). */
    void draw (sm3::dsp::LevelMeter& meter, MeterHoldState& hold, const sm3::state::MeterSettings& settings, float deltaSeconds);

private:
    static constexpr int kMaxChannels = sm3::config::kMaxChannels;

    void updateScale (const sm3::state::MeterSettings& settings, float scaleHeightPx, float labelHeightPx);
    void setChannelLabels (int numChannels);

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

    int labelledChannels = -1;
    std::array<double, kMaxChannels> channelPositions {};
    std::array<std::string, kMaxChannels> channelLabelText {};
    std::array<const char*, kMaxChannels> channelLabels {};

    // Per-frame data (fixed capacity)
    std::array<float, kMaxChannels> xs {};
    std::array<float, kMaxChannels> peakDb {};
    std::array<float, kMaxChannels> rmsDb {};
    std::array<float, kMaxChannels> peakBars {};
    std::array<float, kMaxChannels> rmsBars {};
    std::array<sm3::dsp::PeakBallistics, kMaxChannels> ballistics {};
};
