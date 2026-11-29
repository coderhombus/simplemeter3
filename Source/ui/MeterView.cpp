#include "MeterView.h"

#include "../PluginProcessor.h"
#include "../dsp/MeterEngine.h"
#include "../imgui/core/imgui.h"
#include "../imgui/implot/implot.h"
#include "../state/MeterSettings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
using namespace sm3::dsp;
using sm3::state::LoudnessBar;

// Colours (unchanged from the original meter, plus the loudness bar)
constexpr ImVec4 kDarkGrey   { 0.35546875f, 0.35546875f, 0.35546875f, 1.0f };
constexpr ImVec4 kMediumGrey { 0.471875f, 0.471875f, 0.471875f, 1.0f };
constexpr ImVec4 kLightGrey  { 0.671875f, 0.671875f, 0.671875f, 1.0f };
constexpr ImVec4 kRed        { 1.0f, 0.265625f, 0.37890625f, 1.0f };     // 255 68 97
constexpr ImVec4 kYellow     { 0.9411764706f, 0.80078125f, 0.0f, 1.0f }; // 240 205 0
constexpr ImVec4 kLoudnessBlue { 0.42f, 0.58f, 0.78f, 1.0f };
constexpr float kDarkenAlpha = 0.6f;

constexpr float kBarWidth = 0.8f;            // fraction of the channel slot
constexpr float kTextScale = 0.85f;          // readout font relative to the base size
constexpr float kReadoutTopOffsetDb = 5.0f;  // top readout sits this far below the top of the scale
constexpr float kReadoutGap = 0.07f * kTextScale; // spacing between readout rows, fraction of the meter height
constexpr float kBottomReadoutY = 0.1f;      // fraction of the meter height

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

/** "M -23.0", "M  -INF", optionally with the maximum: "M -23.0 (-18.2)". No allocation. */
void formatLoudness (char* out, std::size_t size, const char* label, float value, bool withMax = false, float max = kFloorDb)
{
    char v[16], m[16];
    if (std::isfinite (value)) std::snprintf (v, sizeof (v), "%5.1f", static_cast<double> (value));
    else                       std::snprintf (v, sizeof (v), " -INF");
    if (! withMax)
    {
        std::snprintf (out, size, "%s %s", label, v);
        return;
    }
    if (std::isfinite (max)) std::snprintf (m, sizeof (m), "%.1f", static_cast<double> (max));
    else                     std::snprintf (m, sizeof (m), "-INF");
    std::snprintf (out, size, "%s %s (%s)", label, v, m);
}

struct Row
{
    char text[48];
    ImVec4 colour;
};
} // namespace

//==============================================================================
MeterView::MeterView (const char* title, bool axisOnRightToUse)
    : plotId (std::string ("##") + title + " Meter"), axisOnRight (axisOnRightToUse)
{
    for (int i = 0; i < kMaxSlots; ++i)
    {
        xs[static_cast<size_t> (i)] = static_cast<float> (i);
        axisPositions[static_cast<size_t> (i)] = i;
    }
}

float MeterView::preferredWidth (int numChannels, bool loudnessBar) noexcept
{
    const int slots = std::max (1, numChannels + (loudnessBar ? 1 : 0));
    return std::max (120.0f, 45.0f + 38.0f * static_cast<float> (slots));
}

void MeterView::setLayout (const sm3::ChannelLayoutInfo& layout)
{
    layoutNames = layout.names;
    layoutChannels = layout.numChannels;
    labelsBuiltFor = -1; // rebuild
}

void MeterView::updateAxisLabels (int numChannels, int loudnessSlot, const char* loudnessLabel)
{
    if (numChannels == labelsBuiltFor && loudnessSlot == labelsLoudnessSlot)
        return;
    labelsBuiltFor = numChannels;
    labelsLoudnessSlot = loudnessSlot;

    for (int ch = 0; ch < numChannels; ++ch)
        axisLabels[static_cast<size_t> (ch)] = ch < layoutChannels ? layoutNames[static_cast<size_t> (ch)].data() : "";
    if (loudnessSlot >= 0)
        axisLabels[static_cast<size_t> (loudnessSlot)] = loudnessLabel;
}

void MeterView::updateScale (const sm3::state::MeterSettings& settings, float scaleHeightPx, float labelHeightPx)
{
    // Whole pixels: avoid relaying out every frame for sub-pixel changes.
    scaleHeightPx = std::round (scaleHeightPx);
    if (settings.range == cachedRange && settings.tickStepDb == cachedTickStep
        && scaleHeightPx == cachedHeightPx && labelHeightPx == cachedLabelHeightPx)
        return;

    cachedRange = settings.range;
    cachedTickStep = settings.tickStepDb;
    cachedHeightPx = scaleHeightPx;
    cachedLabelHeightPx = labelHeightPx;

    const auto ticks = layoutTicks (cachedRange, cachedTickStep, scaleHeightPx, labelHeightPx);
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

void MeterView::resetHolds (MeterHoldState& hold) noexcept
{
    const auto generation = hold.seenResetGeneration;
    hold = MeterHoldState {};
    hold.seenResetGeneration = generation;
    for (auto& b : ballistics) b.reset();
    for (auto& h : peakHolds) h.reset();
    for (auto& h : rmsHolds) h.reset();
    loudnessHold.reset();
}

void MeterView::drawHoldLine (double x, float normalisedY, unsigned int colour) const
{
    const ImVec2 a = ImPlot::PlotToPixels (x - kBarWidth * 0.5, static_cast<double> (normalisedY));
    const ImVec2 b = ImPlot::PlotToPixels (x + kBarWidth * 0.5, static_cast<double> (normalisedY));
    ImPlot::GetPlotDrawList()->AddLine (a, b, colour, 2.0f);
}

void MeterView::draw (sm3::dsp::MeterEngine& meter, MeterHoldState& hold, const sm3::state::MeterSettings& settings, float deltaSeconds)
{
    const int numChannels = std::clamp (meter.getNumChannels(), 0, kMaxChannels);
    const bool truePeak = meter.isTruePeakActive();
    const bool loudness = meter.isLoudnessActive();
    const bool showLoudnessBar = loudness && settings.loudnessBar != LoudnessBar::Off && numChannels > 0;
    const bool barIsMomentary = settings.loudnessBar == LoudnessBar::Momentary;
    const int loudnessSlot = showLoudnessBar ? numChannels : -1;
    const int slots = numChannels + (showLoudnessBar ? 1 : 0);

    // Resets requested by the audio side (playback start) apply even if the editor was closed.
    if (const auto generation = meter.getHoldResetGeneration(); generation != hold.seenResetGeneration)
    {
        hold.seenResetGeneration = generation;
        resetHolds (hold);
    }

    updateAxisLabels (numChannels, loudnessSlot, barIsMomentary ? "M" : "S");

    // Scale height (plot minus the label row) and label size, for the tick layout.
    const ImVec2 plotSize = ImGui::GetContentRegionAvail();
    const float labelHeight = ImGui::GetTextLineHeight();
    const float slotWidthEstimate = (plotSize.x - 30.0f) / static_cast<float> (std::max (1, slots));
    const bool labelChannels = settings.showChannelLabels && slots > 0
                               && slotWidthEstimate >= ImGui::CalcTextSize ("Lfe").x + 2.0f;
    const float axisRow = labelChannels ? labelHeight + 2.0f * ImPlot::GetStyle().LabelPadding.y : 0.0f;
    updateScale (settings, std::max (1.0f, plotSize.y - axisRow), labelHeight * 1.15f);
    const auto& range = cachedRange;

    // --- Measurements (raw) -> drawn values (scaled, ballistics, holds) -------------------
    const float peakHoldTime = settings.peakHold(), rmsHoldTime = settings.rmsHold(), loudHoldTime = settings.loudnessHold();
    float framePeakDb = kFloorDb, frameRmsDb = kFloorDb;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto i = static_cast<size_t> (ch);
        const float samplePeak = meter.getLevel().takePeak (ch);
        const float tp = meter.takeTruePeak (ch); // both are always drained
        peakDb[i] = gainToDb (truePeak ? tp : samplePeak);
        rmsDb[i]  = gainToDb (meter.getLevel().getRms (ch));
        framePeakDb = std::max (framePeakDb, peakDb[i]);
        frameRmsDb  = std::max (frameRmsDb, rmsDb[i]);

        peakBars[i] = dbToNormalised (ballistics[i].step (peakDb[i], deltaSeconds), range);
        rmsBars[i]  = dbToNormalised (rmsDb[i], range);
        if (peakHoldTime != 0.0f) peakHolds[i].step (peakDb[i], peakHoldTime, deltaSeconds);
        if (rmsHoldTime != 0.0f)  rmsHolds[i].step (rmsDb[i], rmsHoldTime, deltaSeconds);
    }
    hold.maxPeakDb = std::max (hold.maxPeakDb, framePeakDb);
    hold.maxRmsDb  = std::max (hold.maxRmsDb, frameRmsDb);

    const auto lufs = meter.getLoudness();
    const float momentaryPeak = meter.takeMomentaryPeak(); // drained every frame
    const float shortTermPeak = meter.takeShortTermPeak();
    float loudnessBarValue = 0.0f;
    if (showLoudnessBar)
    {
        const float latest = barIsMomentary ? lufs.momentary : lufs.shortTerm;
        const float sinceLastFrame = barIsMomentary ? momentaryPeak : shortTermPeak;
        loudnessBarDb = std::isfinite (latest) ? latest : kFloorDb;
        loudnessBarValue = dbToNormalised (loudnessBarDb, range);
        if (loudHoldTime != 0.0f)
            loudnessHold.step (std::isfinite (sinceLastFrame) ? sinceLastFrame : loudnessBarDb, loudHoldTime, deltaSeconds);
    }

    // --- Plot --------------------------------------------------------------------------------
    ImPlot::PushStyleVar (ImPlotStyleVar_PlotPadding, ImVec2 (0, 0));
    ImPlot::PushStyleVar (ImPlotStyleVar_PlotBorderSize, 0.0f);

    if (ImPlot::BeginPlot (plotId.c_str(), plotSize, ImPlotFlags_CanvasOnly | ImPlotFlags_NoFrame))
    {
        ImPlotAxisFlags yFlags = ImPlotAxisFlags_LockMax | ImPlotAxisFlags_NoHighlight;
        if (axisOnRight)                yFlags |= ImPlotAxisFlags_Opposite;
        if (! settings.showTickLabels)  yFlags |= ImPlotAxisFlags_NoTickLabels;

        const ImPlotAxisFlags xFlags = labelChannels
            ? (ImPlotAxisFlags_NoGridLines | ImPlotAxisFlags_NoTickMarks | ImPlotAxisFlags_NoHighlight | ImPlotAxisFlags_NoMenus)
            : ImPlotAxisFlags_NoDecorations;

        ImPlot::SetupAxes (nullptr, nullptr, xFlags, yFlags);
        ImPlot::SetupAxisTicks (ImAxis_Y1, tickPositions.data(), static_cast<int> (tickPositions.size()), tickLabels.data(), false);
        if (labelChannels)
            ImPlot::SetupAxisTicks (ImAxis_X1, axisPositions.data(), slots, axisLabels.data(), false);
        ImPlot::SetupAxisLimits (ImAxis_X1, -0.5, std::max (1, slots) - 0.5, ImGuiCond_Always);
        ImPlot::SetupAxisLimits (ImAxis_Y1, 0.0, 1.0, ImGuiCond_Always);

        if (numChannels > 0)
        {
            ImPlot::SetNextFillStyle (kDarkGrey);
            ImPlot::PlotBars ("Peak", xs.data(), peakBars.data(), numChannels, kBarWidth);
            ImPlot::SetNextFillStyle (kLightGrey);
            ImPlot::PlotBars ("RMS", xs.data(), rmsBars.data(), numChannels, kBarWidth);
        }
        if (showLoudnessBar)
        {
            ImPlot::SetNextFillStyle (kLoudnessBlue);
            ImPlot::PlotBars ("Loudness", &xs[static_cast<size_t> (loudnessSlot)], &loudnessBarValue, 1, kBarWidth);
        }

        // Hold indicators
        ImPlot::PushPlotClipRect();
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto i = static_cast<size_t> (ch);
            if (peakHoldTime != 0.0f && peakHolds[i].heldDb > kFloorDb)
                drawHoldLine (ch, dbToNormalised (peakHolds[i].heldDb, range), ImGui::GetColorU32 (colourFor (peakHolds[i].heldDb, false)));
            if (rmsHoldTime != 0.0f && rmsHolds[i].heldDb > kFloorDb)
                drawHoldLine (ch, dbToNormalised (rmsHolds[i].heldDb, range), ImGui::GetColorU32 (colourFor (rmsHolds[i].heldDb, true)));
        }
        if (showLoudnessBar && loudHoldTime != 0.0f && loudnessHold.heldDb > kFloorDb)
            drawHoldLine (loudnessSlot, dbToNormalised (loudnessHold.heldDb, range), ImGui::GetColorU32 (kLoudnessBlue));
        ImPlot::PopPlotClipRect();

        ImGui::PushFont (nullptr, ImGui::GetStyle().FontSizeBase * kTextScale);

        // Summary readouts (top): the chosen rows, in a fixed order.
        std::array<Row, kMaxRows> rows {};
        int numRows = 0;
        auto addRow = [&] (const ImVec4& colour) -> char* { rows[static_cast<size_t> (numRows)].colour = colour; return rows[static_cast<size_t> (numRows++)].text; };
        if (settings.showPeakReadout)
        {
            char value[16];
            formatReadout (hold.maxPeakDb, value, sizeof (value));
            std::snprintf (addRow (colourFor (hold.maxPeakDb, false)), sizeof (Row::text), truePeak ? "%s TP" : "%s", value);
        }
        if (settings.showRmsReadout)
            formatReadout (hold.maxRmsDb, addRow (colourFor (hold.maxRmsDb, true)), sizeof (Row::text));
        if (loudness)
        {
            if (settings.showMomentary)  formatLoudness (addRow (kLightGrey), sizeof (Row::text), "M", lufs.momentary, settings.showLoudnessMax, lufs.momentaryMax);
            if (settings.showShortTerm)  formatLoudness (addRow (kLightGrey), sizeof (Row::text), "S", lufs.shortTerm, settings.showLoudnessMax, lufs.shortTermMax);
            if (settings.showIntegrated) formatLoudness (addRow (kLightGrey), sizeof (Row::text), "I", lufs.integrated);
            if (settings.showRange)
            {
                char* t = addRow (kLightGrey);
                if (std::isfinite (lufs.range)) std::snprintf (t, sizeof (Row::text), "LRA %.1f", static_cast<double> (lufs.range));
                else                            std::snprintf (t, sizeof (Row::text), "LRA  --");
            }
        }

        const double xCentre = (std::max (1, slots) - 1) * 0.5;
        const double yTop = 1.0 - dbSpanToNormalised (kReadoutTopOffsetDb, range);
        for (int r = 0; r < numRows; ++r)
            shadowedText (rows[static_cast<size_t> (r)].text, xCentre, yTop - kReadoutGap * r, rows[static_cast<size_t> (r)].colour);

        // Per-channel readouts (bottom), when each channel is wide enough for the text.
        const float slotWidth = ImPlot::GetPlotSize().x / static_cast<float> (std::max (1, slots));
        const bool perChannelFits = slotWidth >= ImGui::CalcTextSize ("-90.00").x * 1.05f;
        if (settings.perChannelReadouts && perChannelFits)
        {
            char text[16];
            for (int ch = 0; ch < numChannels; ++ch)
            {
                double y = kBottomReadoutY;
                if (settings.showPeakReadout)
                {
                    formatReadout (peakDb[static_cast<size_t> (ch)], text, sizeof (text));
                    shadowedText (text, ch, y, kMediumGrey);
                    y -= kReadoutGap;
                }
                if (settings.showRmsReadout)
                {
                    formatReadout (rmsDb[static_cast<size_t> (ch)], text, sizeof (text));
                    shadowedText (text, ch, y, kDarkGrey);
                }
            }
        }

        ImGui::PopFont();
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleVar (2);

    // Click anywhere on the meter to reset the holds; right-click for a menu. The meter's child
    // window is the hit area: popups, menus and dialogs on top of it block the hover, so clicks
    // meant for them never reach it. ImPlot makes its canvas the active item on mouse-down,
    // hence AllowWhenBlockedByActiveItem.
    if (ImGui::IsWindowHovered (ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        ImGui::SetMouseCursor (ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked (ImGuiMouseButton_Left))
            resetHolds (hold);
        if (ImGui::IsMouseClicked (ImGuiMouseButton_Right))
            ImGui::OpenPopup ("##meterMenu");
    }
    if (ImGui::BeginPopup ("##meterMenu"))
    {
        if (ImGui::MenuItem ("Reset Holds"))
            resetHolds (hold);
        if (ImGui::MenuItem ("Reset Loudness", nullptr, false, loudness))
            meter.requestLoudnessReset();
        ImGui::EndPopup();
    }
}
