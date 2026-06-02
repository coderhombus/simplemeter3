/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "imgui/core/imgui_impl_opengl3.h"
#include "imgui/core/imgui_impl_juce.h"
#include "imgui/implot/implot.h"
#include "imgui/implot/implot_internal.h"

//==============================================================================
/**
*/
class Simplemeter3AudioProcessorEditor  : public juce::AudioProcessorEditor, public juce::OpenGLRenderer
{
public:
    Simplemeter3AudioProcessorEditor (Simplemeter3AudioProcessor&);
    ~Simplemeter3AudioProcessorEditor() override;

    //=================================ImGui========================================
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;
    
private:
    // This reference is provided as a quick way for your editor to
    // access the processor object that created it.
    Simplemeter3AudioProcessor& audioProcessor;
    
    //=================================ImGui========================================
    juce::OpenGLContext glctx;
    ImGuiContext *imgui_ctx; // only need one for the whole plugin
    std::unique_ptr<ImGui_Juce_Backend> imguiBackend;
    
    static constexpr bool enableMetricsWindow {false};
    static constexpr bool enableStyleWindow {false};
    
    void saveLayout();
    void loadLayout();
    void drawImGui();
    
    std::chrono::high_resolution_clock::time_point lastRender;
    static constexpr float frameRate = 120.0f;
    //=================================ImPlot=======================================
    ImPlotContext *implot_ctx; // only need one for the whole plugin
    
    //==============================================================================

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Simplemeter3AudioProcessorEditor)
};
