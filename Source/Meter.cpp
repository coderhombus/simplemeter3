/*
  ==============================================================================

    Meter.cpp
    Created: 13 Dec 2025 12:01:29pm
    Author:  simon

  ==============================================================================
*/

#include "Meter.h"

ImVec4 Meter::colourByDecibel(float val_dB, bool darker)
{
    ImVec4 col;
    
    if (val_dB > -meterMinDB) {
        col = meterColourRed;
    }
    else if (val_dB > -meterMinDB - 12.0f)
    {
        col = meterColourYellow;
    }
    else{
        col = meterColourLightGrey;
    }
    if (darker) {
        col.w *= meterDarkenAmount; // reduce alpha by 20%
    }
    return col;
}

void Meter::computemeterMaxPeakRMS()
{
    float peakCurrent = *std::max_element(meterCurrentPeak.begin(), meterCurrentPeak.end());
    float rmsCurrent = *std::max_element(meterCurrentRMS.begin(), meterCurrentRMS.end());
    
    if (peakCurrent > meterMaxPeak ) {
        meterMaxPeak = peakCurrent;
    }
    if (rmsCurrent > meterMaxRMS ) {
        meterMaxRMS = rmsCurrent;
    }
}

std::string Meter::meterReadout(float val_dB)
{
    if (val_dB < -0.0f)
        return "-INF";
    
    val_dB += meterMinDB;

    char buffer[32];
    ImFormatString(buffer, sizeof(buffer), "%6.2f", val_dB);
    return buffer;
}

void Meter::detectClicksWrapped(float xCenter, float yOffset)
{
    bool isHoverPeak = detectClicks(meterLongestReadout, xCenter, yOffset) ;
    bool isHoverRMS  = detectClicks(meterLongestReadout, xCenter, yOffset - meterPeakRMSGapScaled) ;

    if (isHoverPeak || isHoverRMS)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (isHoverPeak || isHoverRMS)
            {
                resetMeters();
            }
    }
}

void Meter::resetMeters()
{
    meterMaxPeak = meterMinDB;
    meterMaxRMS  = meterMinDB;
    
}

bool Meter::detectClicks(std::string displayedText, float xPlot, float yPlot)
{
    // --- Detect clicks ---
    ImVec2 mousePos = ImGui::GetMousePos();
    
    // Measure text size in pixels
    ImVec2 textSize = ImGui::CalcTextSize(displayedText.c_str());

    // Convert plot coordinates -> screen coordinates
    ImVec2 screenPos = ImPlot::PlotToPixels(xPlot, yPlot);

    // Compute clickable rectangle (center-aligned)
    ImRect textRect(
        screenPos.x - textSize.x * 0.5f,
        screenPos.y - textSize.y,
        screenPos.x + textSize.x * 0.5f,
        screenPos.y + textSize.y
    );

    // Hover detection
    bool hover = textRect.Contains(mousePos);
    
    return hover;
}

void Meter::PlotShadowedText(const char* txt, float x, float y, ImVec2 align, const ImVec4& textColor, float shadowOffset)
{
    // Shadow (black, 50% alpha)
    ImPlot::PushStyleColor(ImPlotCol_InlayText, ImVec4(0, 0, 0, 0.5f));
    ImPlot::PlotText(txt, x, y, ImVec2(shadowOffset, shadowOffset));
    ImPlot::PopStyleColor();

    // Foreground (actual color)
    ImPlot::PushStyleColor(ImPlotCol_InlayText, textColor);
    ImPlot::PlotText(txt, x, y, ImVec2(0, 0));
    ImPlot::PopStyleColor();
}

void Meter::plotTopText(float xCenter, float yOffset)
{
    PlotShadowedText(meterReadout(meterMaxPeak).c_str(), xCenter, yOffset, meterCentreAlign, colourByDecibel(meterMaxPeak, false), meterFontScaleModified);
    yOffset -= meterPeakRMSGapScaled;
    PlotShadowedText(meterReadout(meterMaxRMS).c_str() , xCenter, yOffset, meterCentreAlign, colourByDecibel(meterMaxRMS, true ), meterFontScaleModified);
}

void Meter::plotBottomText()
{
    
    for (int ch = 0; ch < meterChannelCount; ch++)
    {
        float yOffset = 0.1f * -meterMinDB;
        PlotShadowedText(meterReadout(meterCurrentPeak[ch]).c_str(), (float)ch, yOffset, meterCentreAlign, meterColourMediumGrey);
        yOffset -= meterPeakRMSGapScaled;
        PlotShadowedText(meterReadout(meterCurrentRMS [ch]).c_str(), (float)ch, yOffset, meterCentreAlign, meterColourDarkGrey);
    }
    
}

void Meter::drawMeter()
{
    for (int idx = 0; idx < meterChannelCount; idx++) {
//        meterGetCurrentAtomics(idx);
    }
    updateMeters();
    
    std::vector<float> channelIndex(meterChannelCount);
    std::iota(channelIndex.begin(), channelIndex.end(), 0);
    
    float plotHeight = ImGui::GetContentRegionAvail().y;
    // Make sure width fills child
    ImVec2 plotSize = ImVec2(ImGui::GetContentRegionAvail().x, plotHeight);

    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(0,0));
    ImPlot::PushStyleVar(ImPlotStyleVar_PlotBorderSize, 0.0f);

    
    // === Bar Plot ===
    std::string plotTitle = "## " + getTitle() + std::string(" Meter");
    if (ImPlot::BeginPlot(plotTitle.c_str() , plotSize, ImPlotFlags_CanvasOnly | ImPlotFlags_NoFrame))
    {
        ImPlotAxisFlags yAxisFlags = ImPlotAxisFlags_LockMax | ImPlotAxisFlags_NoHighlight ;
        if (getTitle() == "Output") {
            yAxisFlags += ImPlotAxisFlags_Opposite;
        }
        if (!ticksEnabled) {
            yAxisFlags += ImPlotAxisFlags_NoTickLabels;
        }
        // Setup axes fully flush
        ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, yAxisFlags);
        
        auto skewValue = [&](double val) -> double
        {
            const double range = meterMaxDB - meterMinDB;
            
            // Clamp input strictly to the meter's range
            double norm = juce::jlimit(0.0, 1.0, val / range);

            // Perceptual audio-style skew
//            double skewed = std::pow(norm, 1.0 / skewFactor);
            double skewed = std::pow(norm, skewFactor);
            return skewed * range;
        };

//        if(ticksEnabled)
        {
            yTicksSkewed = yTicks;
            for (auto& element : yTicksSkewed) {
                element = skewValue(element);
            }
            std::vector<const char*> cLabels;
            for (auto& s : yLabels) cLabels.push_back(s.c_str());
            ImPlot::SetupAxisTicks(ImAxis_Y1, yTicksSkewed.data(), (int)yTicksSkewed.size(), cLabels.data(), showDefault);
        }

        ImPlot::SetupAxisLimits(ImAxis_X1, -0.5f, meterChannelCount - 0.5f , ImGuiCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, 0    , meterMaxDB - meterMinDB  , ImGuiCond_Always);
        
        
        // Plot Bars
        
        std::vector<float> rmsSkewed(meterSmoothRMS.begin(), meterSmoothRMS.end());
        std::vector<float> peakSkewed(meterSmoothPeak.begin(), meterSmoothPeak.end());
        for (int i = 0; i < meterChannelCount; ++i) {
            rmsSkewed[i]  = skewValue(meterSmoothRMS[i]);
            peakSkewed[i] = skewValue(meterSmoothPeak[i]);
        }
    
        ImPlot::SetNextFillStyle(meterColourDarkGrey); // Peak
        ImPlot::PlotBars("Peak", channelIndex.data(), peakSkewed.data(), meterChannelCount, kBarWidthPeak);
        
        ImPlot::SetNextFillStyle(meterColourLightGrey); // RMS
        ImPlot::PlotBars("RMS", channelIndex.data(), rmsSkewed.data(), meterChannelCount, kBarWidthRMS);
        
        // Plot Text
        ImGui::PushFont(ImGui::GetFont());  // optional, keeps consistent font
        ImGui::SetWindowFontScale(meterFontScaleModified);
        
        computemeterMaxPeakRMS();
        
        meterPeakRMSGapScaled = meterPeakRMSGap * meterFontScaleModified;
        float xCenter = (meterChannelCount - 1) * 0.5f; // Compute center X position of Meter
        float yOffset = meterMaxDB - meterMinDB - 5.0f; // Compute Y position of top readout
        
        detectClicksWrapped(xCenter, yOffset);
        
        plotTopText(xCenter, yOffset);
        
        if (meterChannelCount <= 2) plotBottomText(); // Only plot bottom readout if in stereo
        
        ImGui::SetWindowFontScale(meterFontScaleDefault);
        ImGui::PopFont();
        
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleVar(2);   // restore previous padding
}
