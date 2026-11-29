#pragma once

#include <JuceHeader.h>

#include "PluginProcessor.h"
#include "ui/MeterView.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>

struct ImGuiContext;
struct ImPlotContext;
class ImGuiJuceInput;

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
class Simplemeter3AudioProcessorEditor final : public juce::AudioProcessorEditor,
                                               private juce::OpenGLRenderer
{
public:
    explicit Simplemeter3AudioProcessorEditor (Simplemeter3AudioProcessor&);
    ~Simplemeter3AudioProcessorEditor() override;

    void resized() override;

private:
    // juce::OpenGLRenderer
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    void drawImGui (sm3::state::MeterSettings& settings, bool& settingsChanged);
    void drawMenuBar (sm3::state::MeterSettings& settings, bool& settingsChanged);
    void drawMeterSettingsDialog (sm3::state::MeterSettings& settings, bool& settingsChanged);
    void resetAllHolds();
    void resetAllLoudness();
    void saveLayout();
    void onVBlank();
    void logFrameEvent (const char* what);

    Simplemeter3AudioProcessor& audioProcessor;

    juce::OpenGLContext glContext;
    ImGuiContext* imguiContext = nullptr;
    ImPlotContext* implotContext = nullptr;
    std::unique_ptr<ImGuiJuceInput> input;
    bool rendererInitialised = false; // GL thread

    MeterView inputView  { "Input", false };
    MeterView outputView { "Output", true };
    bool meterSettingsRequested = false; // GL thread
    std::uint32_t seenLayoutGeneration = ~0u; // GL thread
    std::atomic<int> frameRateCap { 0 };        // written by the GL thread (settings), read by onVBlank

    // Message thread
    static constexpr double kResizeSettleMs = 100.0;
    double lastResizeMs = 0.0;
    double nextFrameDueMs = 0.0; // frame-rate cap
    bool resizeActive = false;
    std::atomic<int> componentWidth { 0 }, componentHeight { 0 }; // for the frame log
    std::FILE* frameLog = nullptr;                                  // SM3_FRAME_LOG
    juce::VBlankAttachment vblank { this, [this] { onVBlank(); } };

    static constexpr bool kShowMetricsWindow = false; // debugging aids
    static constexpr bool kShowStyleEditor = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Simplemeter3AudioProcessorEditor)
};
