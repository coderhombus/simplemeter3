#include "ImGuiEditorHost.h"

#include "framework/imgui/ImGuiJuceInput.h"
#include "third_party/imgui/imgui.h"
#include "third_party/imgui/imgui_impl_opengl3.h"
#include "third_party/implot/implot.h"

#include <utility>

namespace asx::fw
{
/** Sets the editor's ImGui and ImPlot contexts current on the calling thread for a scope. */
struct ImGuiEditorHost::ScopedContexts
{
    ScopedContexts (ImGuiContext* imgui, ImPlotContext* implot)
    {
        ImGui::SetCurrentContext (imgui);
        ImPlot::SetCurrentContext (implot);
    }
    ~ScopedContexts()
    {
        ImPlot::SetCurrentContext (nullptr);
        ImGui::SetCurrentContext (nullptr);
    }
    JUCE_DECLARE_NON_COPYABLE (ScopedContexts)
};

//==============================================================================
ImGuiEditorHost::ImGuiEditorHost (juce::AudioProcessor& processor, const EditorOptions& options)
    : AudioProcessorEditor (&processor), keyboardInputAllowed (options.keyboardFocus)
{
    // ImGui state lives as long as the editor (message thread); only GPU resources follow the GL context.
    imguiContext = ImGui::CreateContext();
    implotContext = ImPlot::CreateContext();
    {
        const ScopedContexts scope (imguiContext, implotContext);

        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr; // the layout is stored in the plugin state instead
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

        if (options.fontData != nullptr)
        {
            ImFontConfig fontConfig;
            fontConfig.FontDataOwnedByAtlas = false; // the font data is static
            fontConfig.OversampleH = 3;
            fontConfig.OversampleV = 3;
            fontConfig.PixelSnapH = false;
            io.FontDefault = io.Fonts->AddFontFromMemoryTTF (const_cast<void*> (options.fontData), options.fontDataSize,
                                                             options.fontSize, &fontConfig);
        }

        ImGui::StyleColorsDark();

        if (options.savedLayout.isNotEmpty())
            ImGui::LoadIniSettingsFromMemory (options.savedLayout.toRawUTF8(), options.savedLayout.getNumBytesAsUTF8());

        input = std::make_unique<ImGuiJuceInput> (*this, *imguiContext);
    }

    setOpaque (false); // nothing is painted by JUCE; the GL renderer fills the component
    setWantsKeyboardFocus (options.keyboardFocus);
    setResizable (true, true);

    if (options.frameLogPath.isNotEmpty())
        frameLog = std::fopen (options.frameLogPath.toRawUTF8(), "a");

    setResizeLimits (options.minWidth, options.minHeight, options.maxWidth, options.maxHeight);
    setSize (options.width, options.height);
    // JUCE's resize grip is a child component, drawn by component painting on top of ImGui
    // (setResizeLimits() re-creates it, so this comes after it). Keep it working but invisible.
    for (auto* child : getChildren())
        if (dynamic_cast<juce::ResizableCornerComponent*> (child) != nullptr)
            child->setAlpha (0.0f);

   #if JUCE_MAJOR_VERSION >= 9
    glContext.setPreferredVersion ({ 3, 2 });
    glContext.setPreferredProfile (juce::OpenGLProfile::core);
   #else
    glContext.setOpenGLVersionRequired (juce::OpenGLContext::openGL3_2);
   #endif
    glContext.setRenderer (this);
    // Repaint scheduling. Measured against JUCE 8.0.11's OpenGLContext (see onVBlank(), resized()):
    // - Continuous repainting off: on macOS the display link would render on the GL thread every
    //   vsync, and with component painting each of those frames takes the MessageManager lock
    //   (the original resize freeze). Frames are requested from a vblank callback instead, which
    //   pauses while the window is being resized.
    // - Component painting on. On macOS JUCE draws each resize step synchronously on the main
    //   thread (handleResize), but every step also wakes the render thread before the native view
    //   has been updated. Only with component painting does a render-thread frame wait for the
    //   MessageManager lock (taken before the GL context lock), which keeps it from drawing a
    //   frame for the old surface in the middle of the resize: that frame was the jitter.
    //   JUCE only allows this setting before attachTo() (switching it while attached races the
    //   render thread: it reads the flag twice per frame), so it stays on. Cost: each frame holds
    //   the MessageManager lock while it renders (about a millisecond), and the editor's
    //   (transparent, unpainted) component image is composited on top.
    glContext.setComponentPaintingEnabled (true);
    glContext.setContinuousRepainting (false); // must be set before attachTo(): on macOS changing it re-attaches
    glContext.setSwapInterval (1);
}

ImGuiEditorHost::~ImGuiEditorHost()
{
    jassert (! rendering); // the derived destructor must call stopRendering()
    stopRendering();
    jassert (! rendererInitialised);

    input.reset();
    if (frameLog != nullptr)
        std::fclose (frameLog);
    ImPlot::DestroyContext (implotContext);
    ImGui::DestroyContext (imguiContext);
}

void ImGuiEditorHost::startRendering()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (std::exchange (rendering, true))
        return;
    glContext.attachTo (*this);
}

void ImGuiEditorHost::stopRendering()
{
    JUCE_ASSERT_MESSAGE_THREAD
    rendering = false;
    glContext.detach(); // stops rendering; calls openGLContextClosing() if the renderer was initialised
}

//==============================================================================
void ImGuiEditorHost::onVBlank()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastResizeMs < kResizeSettleMs)
        return; // live resize: frames come from JUCE's resize rendering only

    if (std::exchange (resizeActive, false))
        logFrameEvent ("resize settled");

    // Optional frame-rate cap. Measurements don't depend on it; it only saves GPU/CPU. Frames are
    // due on a fixed schedule, so the average rate matches the cap even when vblanks are not an
    // exact multiple of it; the 2 ms tolerance absorbs vblank jitter (a 60 fps cap on a 60 Hz
    // display draws every vblank).
    if (const int cap = frameRateCap.load (std::memory_order_relaxed); cap > 0)
    {
        const double period = 1000.0 / cap;
        if (now + 2.0 < nextFrameDueMs)
            return;
        nextFrameDueMs = now - nextFrameDueMs > period ? now + period : nextFrameDueMs + period;
    }

    glContext.triggerRepaint();
}

void ImGuiEditorHost::resized()
{
    lastResizeMs = juce::Time::getMillisecondCounterHiRes();
    componentWidth.store (getWidth(), std::memory_order_relaxed);
    componentHeight.store (getHeight(), std::memory_order_relaxed);

    if (! std::exchange (resizeActive, true))
        logFrameEvent ("resize started");
    logFrameEvent ("resized");

    editorResized (getWidth(), getHeight());
}

//==============================================================================
void ImGuiEditorHost::newOpenGLContextCreated()
{
    const ScopedContexts scope (imguiContext, implotContext);
    rendererInitialised = ImGui_ImplOpenGL3_Init (juce::OpenGLHelpers::getGLSLVersionString().toRawUTF8());
    jassert (rendererInitialised);
}

void ImGuiEditorHost::openGLContextClosing()
{
    if (! rendererInitialised)
        return;

    const ScopedContexts scope (imguiContext, implotContext);
    saveLayout();
    ImGui_ImplOpenGL3_Shutdown(); // GL context is current here; textures are re-created on the next Init
    rendererInitialised = false;
}

void ImGuiEditorHost::renderOpenGL()
{
    if (! rendererInitialised)
        return;

    const ScopedContexts scope (imguiContext, implotContext);

    // Size ImGui from the viewport JUCE set up for *this* frame, not from the component.
    // The component size changes on the message thread before JUCE updates the GL viewport
    // (resized() runs before componentMovedOrResized()), so a frame could otherwise lay out at
    // the new size and draw into the old surface: the whole UI is scaled, which shows as
    // shaking while the window is resized.
    GLint viewport[4] = {};
    juce::gl::glGetIntegerv (juce::gl::GL_VIEWPORT, viewport);
    const auto scale = static_cast<float> (glContext.getRenderingScale());
    if (viewport[2] <= 0 || viewport[3] <= 0 || scale <= 0.0f)
        return;

    if (frameLog != nullptr)
        std::fprintf (frameLog, "%.3f frame thread=%s viewport=%dx%d scale=%.2f component=%dx%d\n",
                      juce::Time::getMillisecondCounterHiRes(),
                      juce::MessageManager::getInstance()->isThisTheMessageThread() ? "main" : "render",
                      viewport[2], viewport[3], static_cast<double> (scale),
                      componentWidth.load (std::memory_order_relaxed), componentHeight.load (std::memory_order_relaxed));
    input->newFrame (static_cast<float> (viewport[2]) / scale, static_cast<float> (viewport[3]) / scale, scale);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    drawFrame();

    if constexpr (kShowMetricsWindow) ImGui::ShowMetricsWindow();
    if constexpr (kShowStyleEditor)   ImGui::ShowStyleEditor();

    ImGui::Render();
    juce::OpenGLHelpers::clear (juce::Colours::black);
    ImGui_ImplOpenGL3_RenderDrawData (ImGui::GetDrawData());

    input->endFrame (keyboardInputAllowed);

    ImGuiIO& io = ImGui::GetIO();
    if (io.WantSaveIniSettings)
    {
        saveLayout();
        io.WantSaveIniSettings = false;
    }
}

void ImGuiEditorHost::saveLayout()
{
    layoutChanged (juce::String::fromUTF8 (ImGui::SaveIniSettingsToMemory()));
}

void ImGuiEditorHost::logFrameEvent (const char* what)
{
    if (frameLog != nullptr)
        std::fprintf (frameLog, "%.3f %s component=%dx%d\n", juce::Time::getMillisecondCounterHiRes(), what, getWidth(), getHeight());
}
} // namespace asx::fw
