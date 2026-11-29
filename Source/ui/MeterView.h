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

    /** What the user asked for on this meter (click, right-click menu). The editor applies it to
        both meters, so every way of resetting resets both. */
    enum class Action { None, ResetHolds, ResetLoudness };

    /** deltaSeconds: time since the previous frame (ImGuiIO::DeltaTime). */
    [[nodiscard]] Action draw (sm3::dsp::MeterEngine& meter, MeterHoldState& hold, const sm3::state::MeterSettings& settings,
               float deltaSeconds);

    /** Channel names for the labels; call when the processor's layout generation changes. */
    void setLayout (const sm3::ChannelLayoutInfo& layout);

    /** Clears holds, max readouts and the peak bars' fall (click on the meter, playback reset). */
    void resetHolds (MeterHoldState& hold) noexcept;

    static constexpr int kMaxChannels = sm3::config::kMaxChannels;
    static constexpr int kMaxSlots = kMaxChannels + 1; // channels + loudness bar
    static constexpr int kMaxRows = 8;

    /** What the last draw() showed, in numbers (for tests and diagnostics). Bars are 0..1 of
        the meter height; dB values are before scaling; holds are kFloorDb when not shown. */
    struct Frame
    {
        struct Row { char text[48] {}; };

        int numChannels = 0;
        int slots = 0;                       // channel bars + loudness bar
        int loudnessSlot = -1;               // -1: no loudness bar
        const char* loudnessLabel = "";      // "M", "S" or "I"
        bool truePeak = false;               // peak values are true peak
        std::array<float, kMaxChannels> peakDb {}, rmsDb {};
        std::array<float, kMaxSlots> peakBars {}, rmsBars {};
        float loudnessBar = 0.0f, loudnessDb = sm3::dsp::kFloorDb;
        std::array<float, kMaxChannels> peakHoldDb {}, rmsHoldDb {};
        float loudnessHoldDb = sm3::dsp::kFloorDb;
        std::array<Row, kMaxRows> rows {};   // summary readouts, top to bottom
        int numRows = 0;
        bool perChannelReadouts = false;     // shown (enabled and wide enough)
        bool channelLabels = false;          // shown (enabled and they fit)
        float axisTextSize = 0.0f;           // font size of the dB values / channel labels
        float readoutTextSize = 0.0f;        // font size of the readouts
    };

    const Frame& lastFrame() const noexcept { return frame; }

private:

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
    float cachedTextScale = -1.0f;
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
    Frame frame;
    std::array<sm3::dsp::PeakBallistics, kMaxChannels> ballistics {};
    std::array<sm3::dsp::HoldIndicator, kMaxChannels> peakHolds {};
    std::array<sm3::dsp::HoldIndicator, kMaxChannels> rmsHolds {};
    sm3::dsp::HoldIndicator loudnessHold {};
};
