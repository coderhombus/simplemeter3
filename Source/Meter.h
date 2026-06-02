// FULL
/*
  ==============================================================================

    Meter.h
    Created: 13 Dec 2025 11:59:38am
    Author:  simon

  ==============================================================================
*/

#pragma once
#include "imgui/core/imgui_impl_opengl3.h"
#include "imgui/core/imgui_impl_juce.h"
#include "imgui/implot/implot.h"
#include "imgui/implot/implot_internal.h"
#include "imgui/knobs/imgui-knobs.h"
#include "RMS.h"

class Meter
{
public:
    Meter(const std::string& title) : instanceTitle(title) {
        initialiseTicks();
    }
    ~Meter() = default;
  
    //====================== Main Functions ======================
    void prepare(double sampleRate, int channelCount, int samplesPerBlock, float windowSizeMS){
        meterChannelCount = channelCount;

        meterCurrentPeak.resize(channelCount, meterMinDB);
        meterSmoothPeak.resize(channelCount, meterMinDB);
        meterCurrentRMS.resize(channelCount, meterMinDB);
        meterSmoothRMS.resize(channelCount, meterMinDB);

        // RMS DSP
        rmsbuffer.prepare(sampleRate, samplesPerBlock, channelCount, windowSizeMS);

        resetMeters();
    }
    
    void reset(){
        rmsbuffer.reset();
        resetMeters();
    }
    
    void process(juce::AudioBuffer<float>& buffer){
        juce::dsp::AudioBlock<const float> block(buffer);
        rmsbuffer.process(block);
    }
    
    //==========================================================================
    // UI thread
    //==========================================================================

    void updateMeters() {
        for (int ch = 0; ch < meterChannelCount; ++ch)
        {
            const float peakDb = rmsbuffer.getPeakdB(ch);
            const float rmsDb = rmsbuffer.getRMSdB(ch);

    //            DBG("peakDb: " + juce::String(peakDb) + " rmsDb: " + juce::String(rmsDb));
            meterCurrentPeak[ch] = -meterMinDB + peakDb;
            meterCurrentRMS[ch]  = -meterMinDB + rmsDb;
            
            meterSmoothPeak[ch] = -meterMinDB + peakDb;
            meterSmoothRMS[ch]  = -meterMinDB + rmsDb;
            
        }
    }
    void drawMeter();

    const std::string& getTitle() const {
        return instanceTitle;
    }
    
    
    //====================== Getters and Setters ======================
    float getRMSWindowSize(){
        return rmsbuffer.getRMSWindowSize();
//        return 300.0f;
    }
    void setRMSWindowSize(float ms){
        rmsbuffer.setRMSWindowSize(ms);
    }
        
    void setSkewFactor (double val) {
        skewFactor = val;
        initialiseTicks();
    }
    double getSkewFactor () { return skewFactor; }
    
    void setMeterMin(float val) {
        meterMinDB = juce::jlimit(-90.00f, meterMaxDB, val);
        meterRangeUpdate();
    }
    float getMeterMin() { return meterMinDB; }
    
    void setMeterMax(float val) {
        meterMaxDB = juce::jlimit(meterMinDB, 30.00f, val);
        meterRangeUpdate();
    }
    float getMeterMax() { return meterMaxDB; }
    
    void setTickStep(float val) {
        tickStep = juce::jlimit(1.0f, 12.0f, val);
        initialiseTicks();
    }
    float getTickStep() { return tickStep; }
    
    bool getTicksEnabled(){
        return ticksEnabled;
    }
    void setTicksEnabled(bool val){
         ticksEnabled = val;
    }

    
    
private:
    
    ASX::RMSBuffer<float> rmsbuffer { ASX::RMSMode::SlidingWindow };
    std::string instanceTitle;
    const std::string classTitle {"Meter"};
    
    // GUI

    // Plot Variables
    static constexpr float  kBarWidthRMS   = 0.8f; // Ratio of total Plot Width
    static constexpr float  kBarWidthPeak  = 0.8f;
    
    // Meter Variables
    float meterMaxDB     = 6.0f;
    float meterMinDB     = -48.00f;
    float meterPeakRMSGap = (meterMaxDB - meterMinDB) * 0.07f; // 7% of meter height ~7dB
    float meterPeakRMSGapScaled = meterPeakRMSGap * meterFontScaleModified;
    
    float skewFactor {1.0f};
    float tickStep = {6.0f};
    bool ticksEnabled {true};
    
    static constexpr std::string  meterLongestReadout = "-90.00";    // used for reliable mouse detection on the readout
    static constexpr int meterLongestReadoutNumChars = 6;            // unused
    
    int meterChannelCount {2};
    std::vector<float> meterCurrentPeak, meterCurrentRMS;
    std::vector<float> meterSmoothPeak, meterSmoothRMS;

    float meterMaxPeak = meterMinDB;
    float meterMaxRMS = meterMinDB;
    
    // Colour Variables
    static constexpr ImVec4 meterColourDarkGrey = ImVec4(0.35546875f, 0.35546875f, 0.35546875f, 1.0f);
    static constexpr ImVec4 meterColourMediumGrey = ImVec4(0.471875f, 0.471875f, 0.471875f, 1.0f);
    static constexpr ImVec4 meterColourLightGrey = ImVec4(0.671875f, 0.671875f, 0.671875f, 1.0f);
    static constexpr ImVec4 meterColourRed = ImVec4{1, 0.265625f, 0.37890625f, 1.0f}; // 255 68 97
    static constexpr ImVec4 meterColourYellow = ImVec4{0.9411764706f, 0.80078125f, 0.f, 1.0f}; // 240 205 0
    static constexpr float meterDarkenAmount = 0.6f;
    
    // Text Variables
    static constexpr float meterFontScaleDefault = 1.0f;
    static constexpr float meterFontScaleModified = 0.85f;
    static constexpr ImVec2 meterCentreAlign = {0.5f, 1.0f};
    

    std::vector<double> yTicks, yTicksSkewed;
    std::vector<std::string> yLabels;
    bool showDefault {false};
    
    ImVec4 colourByDecibel(float val_dB, bool darker);
    void computemeterMaxPeakRMS();
    std::string meterReadout(float val_dB);
    void detectClicksWrapped(float xCenter, float yOffset);
    bool detectClicks(std::string displayedText, float xPlot, float yPlot);
    void PlotShadowedText(const char* txt, float x, float y, ImVec2 align, const ImVec4& textColor, float shadowOffset = 1.0f);
    void plotTopText(float xCenter, float yOffset);
    void plotBottomText();

    void resetMeters();
    
    void initialise(){
        float zP = -meterMinDB;
        yTicks = {zP, zP + 6.0, zP - 6.0, zP - 12.0, zP - 18.0, zP - 24.0, zP - 30.0, zP - 36.0, zP - 48.0, zP - 60.0};
        yLabels = {"0", "6", "-6", "-12", "-18", "-24", "-30", "-36", "-48", "-60"};
        showDefault = false; // disable automatic ticks if using custom
    }
    
    void initialiseTicks() {
        float tickMin = meterMinDB ;
        yTicks.clear();
        yLabels.clear();

        int startTick = static_cast<int>(std::floor(tickMin / tickStep)) * static_cast<int>(tickStep);
        int endTick   = static_cast<int>(std::ceil(meterMaxDB / tickStep)) * static_cast<int>(tickStep);

        for (int t = startTick; t <= endTick; t += static_cast<int>(tickStep)) {
            yTicks.push_back(-meterMinDB + t);          // plot coordinate
            yLabels.push_back(std::to_string(t));      // label text
        }

        showDefault = false;
    }

    void meterRangeUpdate(){
        meterPeakRMSGap = (meterMaxDB - meterMinDB) * 0.07f;
        meterPeakRMSGapScaled = meterPeakRMSGap * meterFontScaleModified;
        initialiseTicks();
    }
};

