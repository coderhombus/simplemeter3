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
constexpr ImVec4 kScaleGrey  { 0.52f, 0.52f, 0.52f, 1.0f };  // dB values: dimmer than the LUFS readouts (kLightGrey)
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
        && scaleHeightPx == cachedHeightPx && labelHeightPx == cachedLabelHeightPx
        && settings.scaleTextPercent == cachedTextScale)
        return;

    cachedRange = settings.range;
    cachedTickStep = settings.tickStepDb;
    cachedHeightPx = scaleHeightPx;
    cachedLabelHeightPx = labelHeightPx;
    cachedTextScale = settings.scaleTextPercent;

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

MeterView::Action MeterView::draw (sm3::dsp::MeterEngine& meter, MeterHoldState& hold, const sm3::state::MeterSettings& settings, float deltaSeconds)
{
    const int numChannels = std::clamp (meter.getNumChannels(), 0, kMaxChannels);
    const bool truePeak = meter.isTruePeakActive();
    const bool loudness = meter.isLoudnessActive();
    const auto barKind = settings.loudnessBar;
    const bool showLoudnessBar = loudness && barKind != LoudnessBar::Off && numChannels > 0;
    const int loudnessSlot = showLoudnessBar ? numChannels : -1;
    const int slots = numChannels + (showLoudnessBar ? 1 : 0);
    const char* loudnessLabel = barKind == LoudnessBar::Momentary ? "M" : barKind == LoudnessBar::ShortTerm ? "S" : "I";

    frame.numChannels = numChannels;
    frame.slots = slots;
    frame.loudnessSlot = loudnessSlot;
    frame.loudnessLabel = showLoudnessBar ? loudnessLabel : "";
    frame.truePeak = truePeak;

    // Resets requested by the audio side (playback start) apply even if the editor was closed.
    if (const auto generation = meter.getHoldResetGeneration(); generation != hold.seenResetGeneration)
    {
        hold.seenResetGeneration = generation;
        resetHolds (hold);
    }

    updateAxisLabels (numChannels, loudnessSlot, loudnessLabel);

    // Scale height (plot minus the label row) and label size, for the tick layout.
    // Axis text (dB values, channel labels) uses its own size: Meter Settings > Scale > Value size.
    const float textScale = settings.scaleTextPercent / 100.0f;
    // Note: Style.FontSizeBase follows PushFont() in ImGui 1.92, so take the base size first.
    const float baseFontSize = ImGui::GetStyle().FontSizeBase;
    ImGui::PushFont (nullptr, baseFontSize * textScale);
    frame.axisTextSize = ImGui::GetFontSize();
    const ImVec2 plotSize = ImGui::GetContentRegionAvail();
    const float labelHeight = ImGui::GetTextLineHeight();
    const float slotWidthEstimate = (plotSize.x - 30.0f) / static_cast<float> (std::max (1, slots));
    const bool labelChannels = settings.showChannelLabels && slots > 0
                               && slotWidthEstimate >= ImGui::CalcTextSize ("Lfe").x + 2.0f;
    frame.channelLabels = labelChannels;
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
        frame.peakDb[i] = gainToDb (truePeak ? tp : samplePeak);
        frame.rmsDb[i]  = gainToDb (meter.getLevel().getRms (ch));
        framePeakDb = std::max (framePeakDb, frame.peakDb[i]);
        frameRmsDb  = std::max (frameRmsDb, frame.rmsDb[i]);

        frame.peakBars[i] = dbToNormalised (ballistics[i].step (frame.peakDb[i], deltaSeconds), range);
        frame.rmsBars[i]  = dbToNormalised (frame.rmsDb[i], range);
        if (peakHoldTime != 0.0f) peakHolds[i].step (frame.peakDb[i], peakHoldTime, deltaSeconds);
        if (rmsHoldTime != 0.0f)  rmsHolds[i].step (frame.rmsDb[i], rmsHoldTime, deltaSeconds);
        frame.peakHoldDb[i] = peakHoldTime != 0.0f ? peakHolds[i].heldDb : kFloorDb;
        frame.rmsHoldDb[i]  = rmsHoldTime != 0.0f ? rmsHolds[i].heldDb : kFloorDb;
    }
    hold.maxPeakDb = std::max (hold.maxPeakDb, framePeakDb);
    hold.maxRmsDb  = std::max (hold.maxRmsDb, frameRmsDb);

    const auto lufs = meter.getLoudness();
    const float momentaryPeak = meter.takeMomentaryPeak(); // drained every frame
    const float shortTermPeak = meter.takeShortTermPeak();
    frame.loudnessBar = 0.0f;
    frame.loudnessDb = kFloorDb;
    frame.loudnessHoldDb = kFloorDb;
    if (showLoudnessBar)
    {
        // Latest value for the bar; the largest value since the last frame for the hold, so a
        // short burst between frames still reaches the hold line.
        float latest = lufs.integrated, sinceLastFrame = lufs.integrated;
        if (barKind == LoudnessBar::Momentary)      { latest = lufs.momentary; sinceLastFrame = momentaryPeak; }
        else if (barKind == LoudnessBar::ShortTerm) { latest = lufs.shortTerm; sinceLastFrame = shortTermPeak; }
        frame.loudnessDb = std::isfinite (latest) ? std::max (latest, kFloorDb) : kFloorDb;
        frame.loudnessBar = dbToNormalised (frame.loudnessDb, range);
        if (loudHoldTime != 0.0f)
        {
            loudnessHold.step (std::isfinite (sinceLastFrame) ? sinceLastFrame : frame.loudnessDb, loudHoldTime, deltaSeconds);
            frame.loudnessHoldDb = loudnessHold.heldDb;
        }
    }

    // --- Summary readouts (top): the chosen rows, in a fixed order ---------------------------
    std::array<ImVec4, kMaxRows> rowColours {};
    frame.numRows = 0;
    auto addRow = [&] (const ImVec4& colour) -> char*
    {
        const auto r = static_cast<size_t> (frame.numRows++);
        rowColours[r] = colour;
        return frame.rows[r].text;
    };
    constexpr auto rowSize = sizeof (Frame::Row::text);
    if (settings.showPeakReadout)
    {
        char value[16];
        formatReadout (hold.maxPeakDb, value, sizeof (value));
        std::snprintf (addRow (colourFor (hold.maxPeakDb, false)), rowSize, truePeak ? "%s TP" : "%s", value);
    }
    if (settings.showRmsReadout)
        formatReadout (hold.maxRmsDb, addRow (colourFor (hold.maxRmsDb, true)), rowSize);
    if (loudness)
    {
        if (settings.showMomentary)  formatLoudness (addRow (kLightGrey), rowSize, "M", lufs.momentary, settings.showLoudnessMax, lufs.momentaryMax);
        if (settings.showShortTerm)  formatLoudness (addRow (kLightGrey), rowSize, "S", lufs.shortTerm, settings.showLoudnessMax, lufs.shortTermMax);
        if (settings.showIntegrated) formatLoudness (addRow (kLightGrey), rowSize, "I", lufs.integrated);
        if (settings.showRange)
        {
            char* t = addRow (kLightGrey);
            if (std::isfinite (lufs.range)) std::snprintf (t, rowSize, "LRA %.1f", static_cast<double> (lufs.range));
            else                            std::snprintf (t, rowSize, "LRA  --");
        }
    }

    // --- Plot --------------------------------------------------------------------------------
    ImPlot::PushStyleVar (ImPlotStyleVar_PlotPadding, ImVec2 (0, 0));
    ImPlot::PushStyleVar (ImPlotStyleVar_PlotBorderSize, 0.0f);
    ImPlot::PushStyleColor (ImPlotCol_AxisText, kScaleGrey);

    frame.perChannelReadouts = false;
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
            ImPlot::PlotBars ("Peak", xs.data(), frame.peakBars.data(), numChannels, kBarWidth);
            ImPlot::SetNextFillStyle (kLightGrey);
            ImPlot::PlotBars ("RMS", xs.data(), frame.rmsBars.data(), numChannels, kBarWidth);
        }
        if (showLoudnessBar)
        {
            ImPlot::SetNextFillStyle (kLoudnessBlue);
            ImPlot::PlotBars ("Loudness", &xs[static_cast<size_t> (loudnessSlot)], &frame.loudnessBar, 1, kBarWidth);
        }

        // Hold indicators
        ImPlot::PushPlotClipRect();
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto i = static_cast<size_t> (ch);
            if (frame.peakHoldDb[i] > kFloorDb)
                drawHoldLine (ch, dbToNormalised (frame.peakHoldDb[i], range), ImGui::GetColorU32 (colourFor (frame.peakHoldDb[i], false)));
            if (frame.rmsHoldDb[i] > kFloorDb)
                drawHoldLine (ch, dbToNormalised (frame.rmsHoldDb[i], range), ImGui::GetColorU32 (colourFor (frame.rmsHoldDb[i], true)));
        }
        if (frame.loudnessHoldDb > kFloorDb)
            drawHoldLine (loudnessSlot, dbToNormalised (frame.loudnessHoldDb, range), ImGui::GetColorU32 (kLoudnessBlue));
        ImPlot::PopPlotClipRect();

        ImGui::PushFont (nullptr, baseFontSize * kTextScale); // readouts: not affected by the scale's value size
        frame.readoutTextSize = ImGui::GetFontSize();

        const double xCentre = (std::max (1, slots) - 1) * 0.5;
        const double yTop = 1.0 - dbSpanToNormalised (kReadoutTopOffsetDb, range);
        for (int r = 0; r < frame.numRows; ++r)
            shadowedText (frame.rows[static_cast<size_t> (r)].text, xCentre, yTop - kReadoutGap * r, rowColours[static_cast<size_t> (r)]);

        // Per-channel readouts (bottom), when each channel is wide enough for the text.
        const float slotWidth = ImPlot::GetPlotSize().x / static_cast<float> (std::max (1, slots));
        const bool perChannelFits = slotWidth >= ImGui::CalcTextSize ("-90.00").x * 1.05f;
        frame.perChannelReadouts = settings.perChannelReadouts && perChannelFits && (settings.showPeakReadout || settings.showRmsReadout);
        if (frame.perChannelReadouts)
        {
            char text[16];
            for (int ch = 0; ch < numChannels; ++ch)
            {
                double y = kBottomReadoutY;
                if (settings.showPeakReadout)
                {
                    formatReadout (frame.peakDb[static_cast<size_t> (ch)], text, sizeof (text));
                    shadowedText (text, ch, y, kMediumGrey);
                    y -= kReadoutGap;
                }
                if (settings.showRmsReadout)
                {
                    formatReadout (frame.rmsDb[static_cast<size_t> (ch)], text, sizeof (text));
                    shadowedText (text, ch, y, kDarkGrey);
                }
            }
        }

        ImGui::PopFont();
        ImPlot::EndPlot(); // axis labels are drawn here, still in the axis text size
    }
    ImPlot::PopStyleColor();
    ImPlot::PopStyleVar (2);
    ImGui::PopFont();

    Action action = Action::None;
    // Click anywhere on the meter to reset the holds; right-click for a menu. The meter's child
    // window is the hit area: popups, menus and dialogs on top of it block the hover, so clicks
    // meant for them never reach it. ImPlot makes its canvas the active item on mouse-down,
    // hence AllowWhenBlockedByActiveItem.
    if (ImGui::IsWindowHovered (ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        ImGui::SetMouseCursor (ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked (ImGuiMouseButton_Left))
            action = Action::ResetHolds;
        if (ImGui::IsMouseClicked (ImGuiMouseButton_Right))
            ImGui::OpenPopup ("##meterMenu");
    }
    if (ImGui::BeginPopup ("##meterMenu"))
    {
        if (ImGui::MenuItem ("Reset Holds"))
            action = Action::ResetHolds;
        const bool anyLoudness = settings.loudnessInput || settings.loudnessOutput;
        if (ImGui::MenuItem ("Reset Loudness", nullptr, false, anyLoudness))
            action = Action::ResetLoudness;
        ImGui::EndPopup();
    }
    return action;
}
