#include "MeterView.h"

#include "../PluginProcessor.h"
#include "../dsp/LevelMeter.h"
#include "../imgui/core/imgui.h"
#include "../imgui/core/imgui_internal.h" // ImRect
#include "../imgui/implot/implot.h"
#include "../state/MeterSettings.h"

#include <algorithm>

namespace
{
using namespace sm3::dsp;

// Colours (unchanged from the original meter)
constexpr ImVec4 kDarkGrey   { 0.35546875f, 0.35546875f, 0.35546875f, 1.0f };
constexpr ImVec4 kMediumGrey { 0.471875f, 0.471875f, 0.471875f, 1.0f };
constexpr ImVec4 kLightGrey  { 0.671875f, 0.671875f, 0.671875f, 1.0f };
constexpr ImVec4 kRed        { 1.0f, 0.265625f, 0.37890625f, 1.0f };     // 255 68 97
constexpr ImVec4 kYellow     { 0.9411764706f, 0.80078125f, 0.0f, 1.0f }; // 240 205 0
constexpr float kDarkenAlpha = 0.6f;

constexpr float kBarWidth = 0.8f;            // fraction of the channel slot
constexpr float kTextScale = 0.85f;          // readout font relative to the base size
constexpr float kReadoutTopOffsetDb = 5.0f;  // top readout sits this far below the top of the scale
constexpr float kReadoutGap = 0.07f * kTextScale; // peak -> RMS readout spacing, fraction of the meter height
constexpr float kBottomReadoutY = 0.1f;      // fraction of the meter height
constexpr int kMaxLabelledChannels = 16;

ImVec4 colourFor (float db, bool darker)
{
    ImVec4 c = kLightGrey;
    switch (levelBand (db))
    {
        case 2: c = kRed; break;
        case 1: c = kYellow; break;
        default: break;
    }
    if (darker)
        c.w *= kDarkenAlpha;
    return c;
}

void shadowedText (const char* text, double x, double y, const ImVec4& colour)
{
    ImPlot::PushStyleColor (ImPlotCol_InlayText, ImVec4 (0, 0, 0, 0.5f));
    ImPlot::PlotText (text, x, y, ImVec2 (1.0f, 1.0f));
    ImPlot::PopStyleColor();
    ImPlot::PushStyleColor (ImPlotCol_InlayText, colour);
    ImPlot::PlotText (text, x, y);
    ImPlot::PopStyleColor();
}

/** True if the mouse is over a readout-sized box centred on plot coordinates (x, y). */
bool isOverReadout (double x, double y)
{
    const ImVec2 size = ImGui::CalcTextSize (kWidestReadout);
    const ImVec2 centre = ImPlot::PlotToPixels (x, y);
    const ImRect box (centre.x - size.x * 0.5f, centre.y - size.y, centre.x + size.x * 0.5f, centre.y + size.y);
    return box.Contains (ImGui::GetMousePos());
}
} // namespace

//==============================================================================
MeterView::MeterView (const char* title, bool axisOnRightToUse)
    : plotId (std::string ("##") + title + " Meter"), axisOnRight (axisOnRightToUse)
{
    for (int ch = 0; ch < kMaxChannels; ++ch)
        xs[static_cast<size_t> (ch)] = static_cast<float> (ch);
}

void MeterView::updateScale (const sm3::state::MeterSettings& settings)
{
    if (settings.range == cachedRange && settings.tickStepDb == cachedTickStep)
        return;

    cachedRange = settings.range;
    cachedTickStep = settings.tickStepDb;

    const auto ticks = makeTicks (cachedRange, cachedTickStep);
    tickPositions.clear();
    tickLabelText.clear();
    tickLabels.clear();
    for (const auto& t : ticks)
    {
        tickPositions.push_back (static_cast<double> (t.position));
        tickLabelText.push_back (t.label);
    }
    for (const auto& s : tickLabelText)
        tickLabels.push_back (s.c_str());
}

void MeterView::setChannelLabels (int numChannels)
{
    if (numChannels == labelledChannels)
        return;
    labelledChannels = numChannels;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& text = channelLabelText[static_cast<size_t> (ch)];
        if (numChannels == 1)      text = "M";
        else if (numChannels == 2) text = ch == 0 ? "L" : "R";
        else                       text = std::to_string (ch + 1);
        channelPositions[static_cast<size_t> (ch)] = ch;
        channelLabels[static_cast<size_t> (ch)] = text.c_str();
    }
}

void MeterView::draw (sm3::dsp::LevelMeter& meter, MeterHoldState& hold, const sm3::state::MeterSettings& settings, float deltaSeconds)
{
    updateScale (settings);
    const auto& range = cachedRange;

    const int numChannels = std::clamp (meter.getNumChannels(), 0, kMaxChannels);
    setChannelLabels (numChannels);

    // Measurements (raw) and what is drawn (scaled, with peak ballistics).
    float framePeakDb = kFloorDb, frameRmsDb = kFloorDb;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto i = static_cast<size_t> (ch);
        peakDb[i] = gainToDb (meter.takePeak (ch));
        rmsDb[i]  = gainToDb (meter.getRms (ch));
        framePeakDb = std::max (framePeakDb, peakDb[i]);
        frameRmsDb  = std::max (frameRmsDb, rmsDb[i]);

        peakBars[i] = dbToNormalised (ballistics[i].step (peakDb[i], deltaSeconds), range);
        rmsBars[i]  = dbToNormalised (rmsDb[i], range);
    }
    hold.maxPeakDb = std::max (hold.maxPeakDb, framePeakDb);
    hold.maxRmsDb  = std::max (hold.maxRmsDb, frameRmsDb);

    const ImVec2 plotSize = ImGui::GetContentRegionAvail();
    ImPlot::PushStyleVar (ImPlotStyleVar_PlotPadding, ImVec2 (0, 0));
    ImPlot::PushStyleVar (ImPlotStyleVar_PlotBorderSize, 0.0f);

    if (ImPlot::BeginPlot (plotId.c_str(), plotSize, ImPlotFlags_CanvasOnly | ImPlotFlags_NoFrame))
    {
        ImPlotAxisFlags yFlags = ImPlotAxisFlags_LockMax | ImPlotAxisFlags_NoHighlight;
        if (axisOnRight)                yFlags |= ImPlotAxisFlags_Opposite;
        if (! settings.showTickLabels)  yFlags |= ImPlotAxisFlags_NoTickLabels;

        const bool labelChannels = numChannels > 0 && numChannels <= kMaxLabelledChannels;
        const ImPlotAxisFlags xFlags = labelChannels
            ? (ImPlotAxisFlags_NoGridLines | ImPlotAxisFlags_NoTickMarks | ImPlotAxisFlags_NoHighlight | ImPlotAxisFlags_NoMenus)
            : ImPlotAxisFlags_NoDecorations;

        ImPlot::SetupAxes (nullptr, nullptr, xFlags, yFlags);
        ImPlot::SetupAxisTicks (ImAxis_Y1, tickPositions.data(), static_cast<int> (tickPositions.size()), tickLabels.data(), false);
        if (labelChannels)
            ImPlot::SetupAxisTicks (ImAxis_X1, channelPositions.data(), numChannels, channelLabels.data(), false);
        ImPlot::SetupAxisLimits (ImAxis_X1, -0.5, std::max (1, numChannels) - 0.5, ImGuiCond_Always);
        ImPlot::SetupAxisLimits (ImAxis_Y1, 0.0, 1.0, ImGuiCond_Always);

        if (numChannels > 0)
        {
            ImPlot::SetNextFillStyle (kDarkGrey);
            ImPlot::PlotBars ("Peak", xs.data(), peakBars.data(), numChannels, kBarWidth);
            ImPlot::SetNextFillStyle (kLightGrey);
            ImPlot::PlotBars ("RMS", xs.data(), rmsBars.data(), numChannels, kBarWidth);
        }

        ImGui::PushFont (nullptr, ImGui::GetStyle().FontSizeBase * kTextScale);

        const double xCentre = (std::max (1, numChannels) - 1) * 0.5;
        const double yTop = 1.0 - dbSpanToNormalised (kReadoutTopOffsetDb, range);

        // Max-hold readouts: click either to reset.
        if (ImPlot::IsPlotHovered() && (isOverReadout (xCentre, yTop) || isOverReadout (xCentre, yTop - kReadoutGap)))
        {
            ImGui::SetMouseCursor (ImGuiMouseCursor_Hand);
            if (ImGui::IsMouseClicked (ImGuiMouseButton_Left))
                hold = MeterHoldState {};
        }

        char text[16];
        formatReadout (hold.maxPeakDb, text, sizeof (text));
        shadowedText (text, xCentre, yTop, colourFor (hold.maxPeakDb, false));
        formatReadout (hold.maxRmsDb, text, sizeof (text));
        shadowedText (text, xCentre, yTop - kReadoutGap, colourFor (hold.maxRmsDb, true));

        // Per-channel readouts (mono/stereo only, as before).
        if (numChannels <= 2)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                formatReadout (peakDb[static_cast<size_t> (ch)], text, sizeof (text));
                shadowedText (text, ch, kBottomReadoutY, kMediumGrey);
                formatReadout (rmsDb[static_cast<size_t> (ch)], text, sizeof (text));
                shadowedText (text, ch, kBottomReadoutY - kReadoutGap, kDarkGrey);
            }
        }

        ImGui::PopFont();
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleVar (2);
}
