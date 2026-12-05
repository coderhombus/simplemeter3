#pragma once

#include <JuceHeader.h>

#include "app/PluginProcessor.h"
#include "meter/ui/MeterView.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>

struct ImGuiContext;
struct ImPlotContext;
namespace asx::fw { class ImGuiJuceInput; }

namespace asx::app
{

/**
    Dear ImGui editor rendered through juce::OpenGLContext.

    Threads and lifetimes
    ---------------------
    - Constructor / destructor (message thread): create and destroy the ImGui and ImPlot
      contexts, the font atlas (CPU side) and the input layer. The GL context is attached
      last and detached first, so rendering never overlaps them.
    - newOpenGLContextCreated / openGLContextClosing (GL context current): create and
      release only GPU resources (ImGui OpenGL3 renderer). They can run several times
      (the editor is hidden/shown); the atlas is re-uploaded automatically.
    - renderOpenGL: the only place ImGui is used per frame. Normally on JUCE's shared render
      thread; on macOS JUCE also calls it on the message thread to draw each live-resize step
      synchronously. JUCE serialises the two (context lock), so "render thread" below means
      "inside a render callback".
    - Frame pacing: a vblank callback on the message thread requests frames; it pauses while
      the window is being resized; component painting stays on (see the constructor for why).
*/
class PluginEditor final : public juce::AudioProcessorEditor,
                                               private juce::OpenGLRenderer
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;

    void resized() override;

private:
    // juce::OpenGLRenderer
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    void drawImGui (meter::MeterSettings& settings, bool& settingsChanged);
    void drawMenuBar (meter::MeterSettings& settings, bool& settingsChanged);
    void drawMeterSettingsDialog (meter::MeterSettings& settings, bool& settingsChanged);
    void resetAllHolds();
    void resetAllLoudness();
    void saveLayout();
    void onVBlank();
    void logFrameEvent (const char* what);

    PluginProcessor& audioProcessor;

    juce::OpenGLContext glContext;
    ImGuiContext* imguiContext = nullptr;
    ImPlotContext* implotContext = nullptr;
    std::unique_ptr<fw::ImGuiJuceInput> input;
    bool rendererInitialised = false; // GL thread

    meter::MeterView inputView  { "Input", false };
    meter::MeterView outputView { "Output", true };
    bool meterSettingsRequested = false; // GL thread
    std::uint32_t seenLayoutGeneration = ~0u; // GL thread
    std::atomic<int> frameRateCap { 0 };        // written by the GL thread (settings), read by onVBlank

    // Message thread
    static constexpr double kResizeSettleMs = 100.0;
    double lastResizeMs = 0.0;
    double nextFrameDueMs = 0.0; // frame-rate cap
    bool resizeActive = false;
    std::atomic<int> componentWidth { 0 }, componentHeight { 0 }; // for the frame log
    std::FILE* frameLog = nullptr;                                  // <PREFIX>_FRAME_LOG (PluginIdentity.h)
    juce::VBlankAttachment vblank { this, [this] { onVBlank(); } };

    static constexpr bool kShowMetricsWindow = false; // debugging aids
    static constexpr bool kShowStyleEditor = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
} // namespace asx::app
