#include "PluginEditor.h"

#include "imgui/core/imgui.h"
#include "imgui/core/imgui_impl_opengl3.h"
#include "imgui/core/imgui_internal.h" // ImGuiDockNodeFlags_NoTabBar
#include "imgui/implot/implot.h"
#include "ui/ImGuiJuceInput.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace
{
constexpr float kFontSize = 16.0f * 0.9f; // logical pixels; ImGui rasterises at the framebuffer scale
constexpr float kMeterWidth = 120.0f;
constexpr float kRackBottomHeight = 120.0f;
const ImVec2 kMainWindowMinSize { 364.0f, 280.0f }; // fits inside the editor's minimum size

/** Tooltip for the last item, wrapped to a readable width. */
void itemTooltip (const char* text, ImGuiHoveredFlags delay = ImGuiHoveredFlags_DelayShort)
{
    if (! ImGui::IsItemHovered (delay))
        return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos (ImGui::GetFontSize() * 24.0f);
    ImGui::TextUnformatted (text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

/** Sets the editor's ImGui and ImPlot contexts current on the calling thread for a scope. */
struct ScopedContexts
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
} // namespace

//==============================================================================
Simplemeter3AudioProcessorEditor::Simplemeter3AudioProcessorEditor (Simplemeter3AudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    const auto settings = p.getSettings();

    // ImGui state lives as long as the editor (message thread); only GPU resources follow the GL context.
    imguiContext = ImGui::CreateContext();
    implotContext = ImPlot::CreateContext();
    {
        const ScopedContexts scope (imguiContext, implotContext);

        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr; // the layout is stored in the plugin state instead
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

        ImFontConfig fontConfig;
        fontConfig.FontDataOwnedByAtlas = false; // BinaryData is static
        fontConfig.OversampleH = 3;
        fontConfig.OversampleV = 3;
        fontConfig.PixelSnapH = false;
        io.FontDefault = io.Fonts->AddFontFromMemoryTTF (const_cast<char*> (BinaryData::RobotoVariableFont_wdthwght_ttf),
                                                         BinaryData::RobotoVariableFont_wdthwght_ttfSize, kFontSize, &fontConfig);

        ImGui::StyleColorsDark();

        const auto layout = p.getGuiLayout();
        if (layout.isNotEmpty())
            ImGui::LoadIniSettingsFromMemory (layout.toRawUTF8(), layout.getNumBytesAsUTF8());

        input = std::make_unique<ImGuiJuceInput> (*this, *imguiContext);
    }

    // Holds-at-reopen: drop peaks that accumulated while the editor was closed.
    for (int i = 0; i < Simplemeter3AudioProcessor::numMeters; ++i)
        for (int ch = 0; ch < sm3::config::kMaxChannels; ++ch)
            p.getMeter (i).takePeak (ch);

    setOpaque (false); // nothing is painted by JUCE; the GL renderer fills the component
    setWantsKeyboardFocus (settings.allowKeyboardInput);
    setResizable (true, true);
    // JUCE's resize grip is a child component: it is only drawn while component painting is on
    // (during resizes), which would make it flash. Keep it working but invisible, as it was
    // before resizes switched painting on.
    for (auto* child : getChildren())
        if (dynamic_cast<juce::ResizableCornerComponent*> (child) != nullptr)
            child->setAlpha (0.0f);

    // Optional frame log for diagnosing resize behaviour in a host:
    //   SM3_FRAME_LOG=/tmp/sm3-frames.log /Applications/REAPER.app/Contents/MacOS/REAPER
    if (const char* logPath = std::getenv ("SM3_FRAME_LOG"); logPath != nullptr && *logPath != 0)
        frameLog = std::fopen (logPath, "a");
    setResizeLimits (sm3::state::MeterSettings::kMinEditorWidth, sm3::state::MeterSettings::kMinEditorHeight,
                     sm3::state::MeterSettings::kMaxEditorSize, sm3::state::MeterSettings::kMaxEditorSize);
    setSize (settings.editorWidth, settings.editorHeight);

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
    //   (the original resize freeze). Frames are requested from a vblank callback instead.
    // - Component painting off normally (no per-frame MessageManager lock), but ON while the
    //   window is being resized. On macOS JUCE draws each resize step synchronously on the main
    //   thread (handleResize), but every step also wakes the render thread before the native view
    //   has been updated. Only with component painting does a render-thread frame wait for the
    //   MessageManager lock (taken before the GL context lock), which keeps it from drawing a
    //   frame for the old surface in the middle of the resize: that frame was the jitter.
    // The initial setSize() above counts as a resize, so painting starts on and is switched off
    // by onVBlank() once the window has settled.
    glContext.setComponentPaintingEnabled (resizeSyncActive);
    glContext.setContinuousRepainting (false); // must be set before attachTo(): on macOS changing it re-attaches
    glContext.setSwapInterval (1);
    glContext.attachTo (*this);
}

Simplemeter3AudioProcessorEditor::~Simplemeter3AudioProcessorEditor()
{
    glContext.detach(); // stops rendering; calls openGLContextClosing() if the renderer was initialised
    jassert (! rendererInitialised);

    input.reset();
    if (frameLog != nullptr)
        std::fclose (frameLog);
    ImPlot::DestroyContext (implotContext);
    ImGui::DestroyContext (imguiContext);
}

void Simplemeter3AudioProcessorEditor::onVBlank()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastResizeMs < kResizeSettleMs)
        return; // live resize: frames come from JUCE's resize rendering only

    if (resizeSyncActive)
    {
        resizeSyncActive = false;
        glContext.setComponentPaintingEnabled (false);
        logFrameEvent ("resize settled: component painting off");
    }

    glContext.triggerRepaint();
}

void Simplemeter3AudioProcessorEditor::resized()
{
    lastResizeMs = juce::Time::getMillisecondCounterHiRes();
    componentWidth.store (getWidth(), std::memory_order_relaxed);
    componentHeight.store (getHeight(), std::memory_order_relaxed);

    if (! resizeSyncActive)
    {
        resizeSyncActive = true;
        glContext.setComponentPaintingEnabled (true);
        logFrameEvent ("resize started: component painting on");
    }
    logFrameEvent ("resized");

    const int w = getWidth(), h = getHeight();
    audioProcessor.updateSettings ([w, h] (sm3::state::MeterSettings& s) {
        s.editorWidth = w;
        s.editorHeight = h;
    });
}

//==============================================================================
void Simplemeter3AudioProcessorEditor::newOpenGLContextCreated()
{
    const ScopedContexts scope (imguiContext, implotContext);
    rendererInitialised = ImGui_ImplOpenGL3_Init (juce::OpenGLHelpers::getGLSLVersionString().toRawUTF8());
    jassert (rendererInitialised);
}

void Simplemeter3AudioProcessorEditor::openGLContextClosing()
{
    if (! rendererInitialised)
        return;

    const ScopedContexts scope (imguiContext, implotContext);
    saveLayout();
    ImGui_ImplOpenGL3_Shutdown(); // GL context is current here; textures are re-created on the next Init
    rendererInitialised = false;
}

void Simplemeter3AudioProcessorEditor::renderOpenGL()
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

    auto settings = audioProcessor.getSettings();
    bool settingsChanged = false;
    drawImGui (settings, settingsChanged);

    if constexpr (kShowMetricsWindow) ImGui::ShowMetricsWindow();
    if constexpr (kShowStyleEditor)   ImGui::ShowStyleEditor();

    ImGui::Render();
    juce::OpenGLHelpers::clear (juce::Colours::black);
    ImGui_ImplOpenGL3_RenderDrawData (ImGui::GetDrawData());

    input->endFrame (settings.allowKeyboardInput);

    if (settingsChanged)
    {
        audioProcessor.updateSettings ([&settings] (sm3::state::MeterSettings& s) {
            const int w = s.editorWidth, h = s.editorHeight; // owned by resized() on the message thread
            s = settings;
            s.editorWidth = w;
            s.editorHeight = h;
        });
    }

    ImGuiIO& io = ImGui::GetIO();
    if (io.WantSaveIniSettings)
    {
        saveLayout();
        io.WantSaveIniSettings = false;
    }
}

void Simplemeter3AudioProcessorEditor::logFrameEvent (const char* what)
{
    if (frameLog != nullptr)
        std::fprintf (frameLog, "%.3f %s component=%dx%d\n", juce::Time::getMillisecondCounterHiRes(), what, getWidth(), getHeight());
}

void Simplemeter3AudioProcessorEditor::saveLayout()
{
    audioProcessor.setGuiLayout (juce::String::fromUTF8 (ImGui::SaveIniSettingsToMemory()));
}

//==============================================================================
void Simplemeter3AudioProcessorEditor::drawImGui (sm3::state::MeterSettings& settings, bool& settingsChanged)
{
    const ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_MenuBar;
    ImGuiDockNodeFlags dockFlags = ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoUndocking;
    dockFlags |= settings.autoHideTabBar ? static_cast<ImGuiDockNodeFlags> (ImGuiDockNodeFlags_AutoHideTabBar)
                                          : static_cast<ImGuiDockNodeFlags> (ImGuiDockNodeFlags_NoTabBar);

    const ImGuiID dock = ImGui::DockSpaceOverViewport (0, nullptr, dockFlags);
    ImGui::SetNextWindowDockID (dock, ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar (ImGuiStyleVar_WindowMinSize, kMainWindowMinSize);

    if (ImGui::Begin ("Default · Main", nullptr, windowFlags))
    {
        drawMenuBar (settings, settingsChanged);
        drawMeterSettingsDialog (settings, settingsChanged);

        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const ImVec2 framePadding = ImGui::GetStyle().FramePadding;
        const float meterHeight = std::max (1.0f, avail.y - (kRackBottomHeight + framePadding.y));
        const float centreWidth = std::max (1.0f, avail.x - kMeterWidth * 2.0f - 4.0f * framePadding.x);
        const ImGuiWindowFlags childFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
        const float dt = ImGui::GetIO().DeltaTime;

        // BeginChild/EndChild must always be paired, whatever BeginChild returns.
        if (ImGui::BeginChild ("Child Window Left", ImVec2 (kMeterWidth, meterHeight), ImGuiChildFlags_Borders, childFlags | ImGuiWindowFlags_NoResize))
            inputView.draw (audioProcessor.getMeter (Simplemeter3AudioProcessor::inputMeterIndex),
                            audioProcessor.getHoldState (Simplemeter3AudioProcessor::inputMeterIndex), settings, dt);
        ImGui::EndChild();

        ImGui::SameLine();
        ImGui::BeginChild ("Child Window Centre", ImVec2 (centreWidth, meterHeight), ImGuiChildFlags_Borders, childFlags);
        ImGui::EndChild();

        ImGui::SameLine();
        if (ImGui::BeginChild ("Child Window Right", ImVec2 (kMeterWidth, meterHeight), ImGuiChildFlags_Borders, childFlags | ImGuiWindowFlags_NoResize))
            outputView.draw (audioProcessor.getMeter (Simplemeter3AudioProcessor::outputMeterIndex),
                             audioProcessor.getHoldState (Simplemeter3AudioProcessor::outputMeterIndex), settings, dt);
        ImGui::EndChild();

        ImGui::BeginChild ("Child Window Bottom", ImVec2 (0, kRackBottomHeight), ImGuiChildFlags_Borders);
        ImGui::EndChild();
    }
    ImGui::End(); // always paired with Begin
    ImGui::PopStyleVar();
}

void Simplemeter3AudioProcessorEditor::drawMenuBar (sm3::state::MeterSettings& settings, bool& settingsChanged)
{
    if (! ImGui::BeginMenuBar())
        return;

    auto tooltip = [] (const char* text) { itemTooltip (text, ImGuiHoveredFlags_DelayNormal); };

    if (ImGui::BeginMenu ("Settings"))
    {
        // "..." = opens a dialog (the dialog itself is drawn by drawMeterSettingsDialog()).
        if (ImGui::MenuItem ("Meters..."))
            meterSettingsRequested = true;
        tooltip ("Measurement and scale settings for both meters");

        ImGui::Separator();

        // Checkboxes keep the tick on the left and leave the menu open while toggling.
        settingsChanged |= ImGui::Checkbox ("Show Tab Bar", &settings.autoHideTabBar);
        tooltip ("Shows the docking tab button (top-left corner)");
        settingsChanged |= ImGui::Checkbox ("Allow Keyboard Input", &settings.allowKeyboardInput);
       #if JUCE_MAC
        tooltip ("Lets the plugin window take keyboard focus, so you can type values (Cmd+click a slider). "
                 "Keys are only used while a value is being typed; otherwise they go to the host.\n\n"
                 "REAPER keeps Cmd+C/V, Space and Return for itself unless \"Send all keyboard input to plug-in\" "
                 "is enabled in the FX window menu. Right-click a slider to copy/paste without it.");
       #else
        tooltip ("Lets the plugin window take keyboard focus, so you can type values (Ctrl+click a slider). "
                 "Keys are only used while a value is being typed; otherwise they go to the host.\n\n"
                 "REAPER keeps Ctrl+C/V, Space and Return for itself unless \"Send all keyboard input to plug-in\" "
                 "is enabled in the FX window menu. Right-click a slider to copy/paste without it.");
       #endif

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu ("Help"))
    {
        if (ImGui::BeginMenu ("Mouse & Keyboard"))
        {
           #if JUCE_MAC
            constexpr const char* typeValue = "Cmd + Click slider";
            constexpr const char* copyPaste = "Cmd + C / Cmd + V";
           #else
            constexpr const char* typeValue = "Ctrl + Click slider";
            constexpr const char* copyPaste = "Ctrl + C / Ctrl + V";
           #endif

            if (ImGui::BeginTable ("Shortcuts", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
            {
                auto row = [] (const char* action, const char* effect)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex (0);
                    ImGui::TextUnformatted (action);
                    ImGui::TableSetColumnIndex (1);
                    ImGui::TextUnformatted (effect);
                };
                row ("Click meter", "Reset peak and RMS holds");
                row (typeValue, "Type a value");
                row ("Enter / Esc", "Apply / cancel a typed value");
                row (copyPaste, "Copy / paste a typed value");
                row ("Right-click slider", "Copy / paste / reset a value");
                ImGui::EndTable();
            }
            ImGui::Spacing();
            ImGui::PushTextWrapPos (ImGui::GetFontSize() * 26.0f);
            ImGui::TextDisabled ("Some hosts keep %s for themselves (REAPER: enable \"Send all keyboard input to plug-in\" in the FX window menu). The right-click menu always works.", copyPaste);
            ImGui::PopTextWrapPos();
            ImGui::EndMenu();
        }

        ImGui::Separator();
        ImGui::TextDisabled ("%s %s", JucePlugin_Name, JucePlugin_VersionString);
        ImGui::EndMenu();
    }

    ImGui::EndMenuBar();
}

void Simplemeter3AudioProcessorEditor::drawMeterSettingsDialog (sm3::state::MeterSettings& settings, bool& settingsChanged)
{
    using sm3::dsp::LevelMeter;
    using sm3::dsp::MeterRange;
    const ImGuiSliderFlags sliderFlags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat;
    constexpr const char* kDialogName = "Meter Settings";

    // Opened from the menu, but drawn here at window level: a popup drawn inside a menu would
    // disappear as soon as the menu closes.
    if (std::exchange (meterSettingsRequested, false))
        ImGui::OpenPopup (kDialogName);

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos (viewport->GetCenter(), ImGuiCond_Appearing, ImVec2 (0.5f, 0.5f));

    // A regular (non-modal) popup: a click anywhere outside closes it, like a menu. ImGui
    // closes it at the end of the frame in which the click happened, and during that frame the
    // windows underneath are not hoverable, so the dismissing click never reaches the meters.
    if (! ImGui::BeginPopup (kDialogName, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;

    ImGui::TextUnformatted (kDialogName);
    ImGui::Separator();

    auto tooltip = [] (const char* text) { itemTooltip (text); };

    // Right-click menu for a value: Copy / Paste / Reset. Works with the mouse only, so it does
    // not depend on the host passing Cmd/Ctrl+C/V to the plugin.
    // Must directly follow its slider (it attaches to the last item; a tooltip in between
    // would change that item and with it the popup's ID).
    auto valueMenu = [this, &settingsChanged] (const char* menuId, float& value, float minValue, float maxValue, float defaultValue, const char* format)
    {
        if (ImGui::IsItemClicked (ImGuiMouseButton_Right))
            input->requestClipboardRefresh();

        if (! ImGui::BeginPopupContextItem (menuId))
            return;

        if (ImGui::MenuItem ("Copy"))
        {
            char text[32];
            std::snprintf (text, sizeof (text), format, static_cast<double> (value));
            ImGui::SetClipboardText (juce::String (text).trim().toRawUTF8());
        }

        const char* clip = ImGui::GetClipboardText();
        char* end = nullptr;
        const float pasted = clip != nullptr ? std::strtof (clip, &end) : 0.0f;
        const bool canPaste = clip != nullptr && end != clip && std::isfinite (pasted);
        if (ImGui::MenuItem ("Paste", nullptr, false, canPaste))
        {
            value = juce::jlimit (minValue, maxValue, pasted);
            settingsChanged = true;
        }

        ImGui::Separator();
        if (ImGui::MenuItem ("Reset to Default"))
        {
            value = defaultValue;
            settingsChanged = true;
        }
        ImGui::EndPopup();
    };

    const sm3::state::MeterSettings defaults;
    ImGui::PushItemWidth (ImGui::GetFontSize() * 14.0f);

    ImGui::SeparatorText ("Measurement");

    static constexpr const char* kModes[] = { "Sliding window", "Exponential" };
    int mode = static_cast<int> (settings.rmsMode);
    if (ImGui::Combo ("RMS Mode", &mode, kModes, IM_ARRAYSIZE (kModes)))
    {
        settings.rmsMode = static_cast<sm3::dsp::RmsMode> (mode);
        settingsChanged = true;
    }
    tooltip ("Sliding window: true RMS over the window length.\nExponential: the window length is the time constant.");

    settingsChanged |= ImGui::SliderFloat ("RMS Window", &settings.rmsWindowMs, LevelMeter::kMinWindowMs,
                                           LevelMeter::kMaxWindowMs, "%.1f ms", sliderFlags | ImGuiSliderFlags_Logarithmic);
    valueMenu ("##rmsWindowMenu", settings.rmsWindowMs, LevelMeter::kMinWindowMs, LevelMeter::kMaxWindowMs, defaults.rmsWindowMs, "%.1f");
    tooltip ("RMS integration time");

    ImGui::SeparatorText ("Scale");

    // Min/max can't cross: each slider is bounded by the other.
    const float minLimit = settings.range.maxDb - MeterRange::kMinSpanDb;
    settingsChanged |= ImGui::SliderFloat ("Minimum", &settings.range.minDb, MeterRange::kLowestMinDb, minLimit, "%.1f dB", sliderFlags);
    valueMenu ("##minMenu", settings.range.minDb, MeterRange::kLowestMinDb, minLimit, std::min (defaults.range.minDb, minLimit), "%.1f");
    tooltip ("Bottom of the meter scale");

    const float maxLimit = settings.range.minDb + MeterRange::kMinSpanDb;
    settingsChanged |= ImGui::SliderFloat ("Maximum", &settings.range.maxDb, maxLimit, MeterRange::kHighestMaxDb, "%.1f dB", sliderFlags);
    valueMenu ("##maxMenu", settings.range.maxDb, maxLimit, MeterRange::kHighestMaxDb, std::max (defaults.range.maxDb, maxLimit), "%.1f");
    tooltip ("Top of the meter scale");

    settingsChanged |= ImGui::SliderFloat ("Skew", &settings.range.skew, MeterRange::kMinSkew,
                                           MeterRange::kMaxSkew, "%.2f", sliderFlags | ImGuiSliderFlags_Logarithmic);
    valueMenu ("##skewMenu", settings.range.skew, MeterRange::kMinSkew, MeterRange::kMaxSkew, defaults.range.skew, "%.2f");
    tooltip ("Scale non-linearity. 1 = linear in dB; above 1 gives more room to loud levels, below 1 to quiet ones.");

    int tickStep = static_cast<int> (settings.tickStepDb);
    if (ImGui::SliderInt ("Tick Step", &tickStep, 1, 12, "%d dB", sliderFlags))
    {
        settings.tickStepDb = static_cast<float> (tickStep);
        settingsChanged = true;
    }
    valueMenu ("##tickMenu", settings.tickStepDb, 1.0f, 12.0f, defaults.tickStepDb, "%.0f");
    tooltip ("Interval of the scale ticks and labels. Where the scale is compressed, labels that would overlap are left out; their ticks remain.");
    settings.tickStepDb = std::round (settings.tickStepDb);

    settingsChanged |= ImGui::Checkbox ("Show Scale Values", &settings.showTickLabels);
    tooltip ("Shows the dB values next to the scale");

    ImGui::PopItemWidth();
    ImGui::Spacing();
    ImGui::Separator();

    if (ImGui::Button ("Reset to Defaults"))
    {
        settings.rmsMode = defaults.rmsMode;
        settings.rmsWindowMs = defaults.rmsWindowMs;
        settings.range = defaults.range;
        settings.tickStepDb = defaults.tickStepDb;
        settings.showTickLabels = defaults.showTickLabels;
        settingsChanged = true;
    }
    ImGui::SameLine();
    // Escape closes the dialog unless it is cancelling a typed value or a context menu is open.
    if (ImGui::Button ("Close") || (ImGui::IsWindowFocused() && ! ImGui::IsAnyItemActive() && ImGui::IsKeyPressed (ImGuiKey_Escape, false)))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
}
