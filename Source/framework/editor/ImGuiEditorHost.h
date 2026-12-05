#pragma once

#include <JuceHeader.h>

#include "framework/params/ParameterGestureQueue.h"

#include <atomic>
#include <cstdio>
#include <memory>

struct ImGuiContext;
struct ImPlotContext;

namespace asx::fw
{
class ImGuiJuceInput;

/** How an ImGuiEditorHost starts: window size and limits, font, saved layout, diagnostics. */
struct EditorOptions
{
    int width = 800, height = 600;
    int minWidth = 400, minHeight = 300, maxWidth = 4096, maxHeight = 4096;

    const void* fontData = nullptr; ///< TTF in static memory (BinaryData); nullptr = ImGui's default font
    int fontDataSize = 0;
    float fontSize = 14.4f;         ///< logical pixels; ImGui rasterises at the framebuffer scale

    juce::String savedLayout;       ///< ImGui ini text from a previous session (dock layout)
    bool keyboardFocus = false;     ///< whether the window may take keyboard focus (setKeyboardInputAllowed)
    juce::String frameLogPath;      ///< non-empty: append per-frame diagnostics to this file
};

/**
    A juce::AudioProcessorEditor that hosts Dear ImGui (and ImPlot) through a
    juce::OpenGLContext. A plugin's editor derives from it and implements drawFrame().

    Lifetime (derived classes must follow this)
    -------------------------------------------
    - The constructor creates the ImGui/ImPlot contexts, the font atlas and the input layer
      (message thread). It does not start rendering: the derived class calls startRendering()
      at the end of its constructor, once everything drawFrame() uses exists.
    - The derived destructor calls stopRendering() first, so no frame runs while its members
      are destroyed. ~ImGuiEditorHost() asserts that it did.
    - newOpenGLContextCreated / openGLContextClosing create and release only GPU resources and
      can run several times (the editor is hidden and shown).

    Threads
    -------
    - drawFrame() runs inside JUCE's render callback: normally on JUCE's shared OpenGL render
      thread; on macOS JUCE also renders each live-resize step on the message thread. JUCE
      serialises the two, so "render thread" below means "inside a render callback".
      The ImGui and ImPlot contexts are current (thread-local) for its duration.
    - Frames are requested from a vblank callback (message thread) that pauses while the window
      is being resized; an optional cap limits the frame rate.

    Why the OpenGL settings are what they are (measured against JUCE 8.0.11; see the .cpp):
    continuous repainting off and component painting on. Changing either after construction
    breaks the resize fix, so neither is exposed.
*/
class ImGuiEditorHost : public juce::AudioProcessorEditor,
                        private juce::OpenGLRenderer
{
public:
    ImGuiEditorHost (juce::AudioProcessor&, const EditorOptions&);
    ~ImGuiEditorHost() override;

    void resized() override;

protected:
    /** Render thread: build this frame's UI. Called between ImGui::NewFrame() and Render(). */
    virtual void drawFrame() = 0;

    /** Message thread: the window size changed (store it to restore the size next time). */
    virtual void editorResized (int /*width*/, int /*height*/) {}

    /** Render thread: ImGui's layout (ini text) changed or the GL context is closing. */
    virtual void layoutChanged (const juce::String& /*iniText*/) {}

    /** Call at the end of the derived constructor / start of the derived destructor. */
    void startRendering();
    void stopRendering();

    /** Render thread. Whether keys go to ImGui while it is typing (see ImGuiJuceInput). */
    void setKeyboardInputAllowed (bool allowed) noexcept { keyboardInputAllowed = allowed; }

    /** Render thread: where parameter controls send their edits (to the message thread). */
    params::ParameterGestureQueue& parameterGestures() noexcept { return gestureQueue; }

    /** Any thread. Frames per second; 0 = every display refresh. */
    void setFrameRateCap (int framesPerSecond) noexcept { frameRateCap.store (framesPerSecond, std::memory_order_relaxed); }

private:
    struct ScopedContexts;

    // juce::OpenGLRenderer
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    void onVBlank();
    void saveLayout();
    void logFrameEvent (const char* what);

    params::ParameterGestureQueue gestureQueue; // destroyed after the GL context is detached
    juce::OpenGLContext glContext;
    ImGuiContext* imguiContext = nullptr;
    ImPlotContext* implotContext = nullptr;
    std::unique_ptr<ImGuiJuceInput> input;
    bool rendererInitialised = false; // render thread
    bool keyboardInputAllowed = false; // render thread
    bool rendering = false;            // message thread
    std::atomic<int> frameRateCap { 0 };

    // Message thread
    static constexpr double kResizeSettleMs = 100.0;
    double lastResizeMs = 0.0;
    double nextFrameDueMs = 0.0; // frame-rate cap
    bool resizeActive = false;
    std::atomic<int> componentWidth { 0 }, componentHeight { 0 }; // for the frame log
    std::FILE* frameLog = nullptr;
    juce::VBlankAttachment vblank { this, [this] { onVBlank(); } };

    static constexpr bool kShowMetricsWindow = false; // debugging aids
    static constexpr bool kShowStyleEditor = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ImGuiEditorHost)
};
} // namespace asx::fw
