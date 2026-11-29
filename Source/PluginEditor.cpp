#include "PluginEditor.h"

#include "imgui/core/imgui.h"
#include "imgui/core/imgui_impl_opengl3.h"
#include "imgui/core/imgui_internal.h" // ImGuiDockNodeFlags_NoTabBar
#include "imgui/implot/implot.h"
#include "ui/ImGuiJuceInput.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <utility>

namespace
{
constexpr float kMeterWidth = 120.0f; // fixed: more channels make the bars narrower, not the meter wider
constexpr float kFontSize = 16.0f * 0.9f; // logical pixels; ImGui rasterises at the framebuffer scale
constexpr float kRackBottomHeight = 120.0f;
const ImVec2 kMainWindowMinSize { 364.0f, 280.0f }; // fits inside the editor's minimum size

/** Tooltip for the last item. Line breaks are written into the text (no automatic wrapping),
    so each tooltip keeps the shape it was written with. */
void itemTooltip (const char* text, ImGuiHoveredFlags delay = ImGuiHoveredFlags_DelayShort)
{
    if (! ImGui::IsItemHovered (delay))
        return;
    ImGui::BeginTooltip();
    ImGui::TextUnformatted (text);
    ImGui::EndTooltip();
}

/** x (window-local) where a control of this width must start to end at the right edge of the
    content region. Call at the start of a row. */
float rightAlignedX (float controlWidth)
{
    return ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - controlWidth;
}

/** Every title of a setting row in the Meter Settings dialog. Controls start in one column
    after the widest of them, so sliders and button rows line up across rows and tabs. */
constexpr const char* kSettingTitles[] = { "Mode", "Window", "History", "Loudness bar", "Hold time",
                                           "Minimum", "Maximum", "Skew", "Tick Step", "Value size",
                                           "Frame rate (fps)" };

/** Setting row: the title, then the next item starts at the controls' column (left-aligned). */
void settingRow (const char* title)
{
    float column = 0.0f;
    for (const char* t : kSettingTitles)
        column = std::max (column, ImGui::CalcTextSize (t).x);
    jassert (ImGui::CalcTextSize (title, nullptr, true).x <= column); // add new titles to kSettingTitles
    column += 2.0f * ImGui::GetStyle().ItemSpacing.x;

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted (title, ImGui::FindRenderedTextEnd (title));
    ImGui::SameLine (ImGui::GetCursorStartPos().x + column);
}

/** A row of buttons acting as one selector (like radio buttons, but horizontal and compact),
    with its title on the left. Returns true when the selection changed. */
bool buttonSelector (const char* title, int& selected, const char* const* options, int numOptions)
{
    constexpr float spacing = 1.0f;
    ImGui::PushID (title);
    settingRow (title);
    bool changed = false;
    ImGui::PushStyleVar (ImGuiStyleVar_ItemSpacing, ImVec2 (spacing, ImGui::GetStyle().ItemSpacing.y));
    ImGui::BeginGroup(); // one item for tooltips
    for (int i = 0; i < numOptions; ++i)
    {
        if (i > 0)
            ImGui::SameLine();
        const bool isSelected = i == selected;
        if (isSelected)
            ImGui::PushStyleColor (ImGuiCol_Button, ImGui::GetStyleColorVec4 (ImGuiCol_ButtonActive));
        ImGui::PushID (i);
        if (ImGui::Button (options[i]) && ! isSelected)
        {
            selected = i;
            changed = true;
        }
        ImGui::PopID();
        if (isSelected)
            ImGui::PopStyleColor();
    }
    ImGui::EndGroup();
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

/** Hold-time selector over MeterSettings::kHoldChoices. */
bool holdSelector (const char* title, float& seconds)
{
    static constexpr const char* kLabels[] = { "0.5 s", "1 s", "2 s", "3 s", "5 s", "10 s", "Inf" };
    static_assert (std::size (kLabels) == std::size (sm3::state::MeterSettings::kHoldChoices));
    int index = 0;
    for (int i = 0; i < static_cast<int> (std::size (kLabels)); ++i)
        if (sm3::state::MeterSettings::kHoldChoices[i] == seconds)
            index = i;
    if (! buttonSelector (title, index, kLabels, static_cast<int> (std::size (kLabels))))
        return false;
    seconds = sm3::state::MeterSettings::kHoldChoices[index];
    return true;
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
    {
        auto& meter = p.getMeter (i);
        for (int ch = 0; ch < sm3::config::kMaxChannels; ++ch)
        {
            meter.getLevel().takePeak (ch);
            meter.takeTruePeak (ch);
        }
        meter.takeMomentaryPeak();
        meter.takeShortTermPeak();
    }
    frameRateCap.store (settings.frameRateCap, std::memory_order_relaxed);

    setOpaque (false); // nothing is painted by JUCE; the GL renderer fills the component
    setWantsKeyboardFocus (settings.allowKeyboardInput);
    setResizable (true, true);

    // Optional frame log for diagnosing resize behaviour in a host:
    //   SM3_FRAME_LOG=/tmp/sm3-frames.log /Applications/REAPER.app/Contents/MacOS/REAPER
    if (const char* logPath = std::getenv ("SM3_FRAME_LOG"); logPath != nullptr && *logPath != 0)
        frameLog = std::fopen (logPath, "a");
    setResizeLimits (sm3::state::MeterSettings::kMinEditorWidth, sm3::state::MeterSettings::kMinEditorHeight,
                     sm3::state::MeterSettings::kMaxEditorSize, sm3::state::MeterSettings::kMaxEditorSize);
    setSize (settings.editorWidth, settings.editorHeight);
    // JUCE's resize grip is a child component, drawn by component painting on top of ImGui
    // (setResizeLimits() re-creates it, so this comes after it).
    // Keep it working but invisible, as in the original UI.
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

    if (std::exchange (resizeActive, false))
        logFrameEvent ("resize settled");

    // Optional frame-rate cap. Measurements don't depend on it (the audio thread keeps maxima
    // between frames, and ballistics/holds are time-based); it only saves GPU/CPU. Frames are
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

void Simplemeter3AudioProcessorEditor::resized()
{
    lastResizeMs = juce::Time::getMillisecondCounterHiRes();
    componentWidth.store (getWidth(), std::memory_order_relaxed);
    componentHeight.store (getHeight(), std::memory_order_relaxed);

    if (! std::exchange (resizeActive, true))
        logFrameEvent ("resize started");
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
    frameRateCap.store (settings.frameRateCap, std::memory_order_relaxed);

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

        // The channel layout (names) changes only in prepareToPlay; copy it when it does.
        if (const auto generation = audioProcessor.getLayoutGeneration(); generation != seenLayoutGeneration)
        {
            seenLayoutGeneration = generation;
            const auto layout = audioProcessor.getLayoutInfo();
            inputView.setLayout (layout);
            outputView.setLayout (layout);
        }

        auto& inputMeter = audioProcessor.getMeter (Simplemeter3AudioProcessor::inputMeterIndex);
        auto& outputMeter = audioProcessor.getMeter (Simplemeter3AudioProcessor::outputMeterIndex);

        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const ImVec2 framePadding = ImGui::GetStyle().FramePadding;
        const float meterHeight = std::max (1.0f, avail.y - (kRackBottomHeight + framePadding.y));
        const float inputWidth = kMeterWidth, outputWidth = kMeterWidth;
        const float centreWidth = std::max (1.0f, avail.x - inputWidth - outputWidth - 4.0f * framePadding.x);
        const ImGuiWindowFlags childFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
        const float dt = ImGui::GetIO().DeltaTime;

        MeterView::Action inputAction = MeterView::Action::None, outputAction = MeterView::Action::None;

        // BeginChild/EndChild must always be paired, whatever BeginChild returns.
        if (ImGui::BeginChild ("Child Window Left", ImVec2 (inputWidth, meterHeight), ImGuiChildFlags_Borders, childFlags | ImGuiWindowFlags_NoResize))
            inputAction = inputView.draw (inputMeter, audioProcessor.getHoldState (Simplemeter3AudioProcessor::inputMeterIndex), settings, dt);
        ImGui::EndChild();

        ImGui::SameLine();
        ImGui::BeginChild ("Child Window Centre", ImVec2 (centreWidth, meterHeight), ImGuiChildFlags_Borders, childFlags);
        ImGui::EndChild();

        ImGui::SameLine();
        if (ImGui::BeginChild ("Child Window Right", ImVec2 (outputWidth, meterHeight), ImGuiChildFlags_Borders, childFlags | ImGuiWindowFlags_NoResize))
            outputAction = outputView.draw (outputMeter, audioProcessor.getHoldState (Simplemeter3AudioProcessor::outputMeterIndex), settings, dt);
        ImGui::EndChild();

        // Resets from either meter (click, right-click menu) apply to both.
        for (const auto action : { inputAction, outputAction })
        {
            if (action == MeterView::Action::ResetHolds)    resetAllHolds();
            if (action == MeterView::Action::ResetLoudness) resetAllLoudness();
        }

        ImGui::BeginChild ("Child Window Bottom", ImVec2 (0, kRackBottomHeight), ImGuiChildFlags_Borders);
        ImGui::EndChild();
    }
    ImGui::End(); // always paired with Begin
    ImGui::PopStyleVar();
}


void Simplemeter3AudioProcessorEditor::resetAllHolds()
{
    inputView.resetHolds (audioProcessor.getHoldState (Simplemeter3AudioProcessor::inputMeterIndex));
    outputView.resetHolds (audioProcessor.getHoldState (Simplemeter3AudioProcessor::outputMeterIndex));
}

void Simplemeter3AudioProcessorEditor::resetAllLoudness()
{
    for (int i = 0; i < Simplemeter3AudioProcessor::numMeters; ++i)
        audioProcessor.getMeter (i).requestLoudnessReset();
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
        tooltip ("Measurement, readout, hold and scale settings\nfor both meters");

        ImGui::Separator();

        if (ImGui::MenuItem ("Reset Holds"))
            resetAllHolds();
        tooltip ("Clears the hold indicators and the peak/RMS maxima\n(same as clicking a meter)");

        const bool anyLoudness = audioProcessor.getMeter (0).isLoudnessActive() || audioProcessor.getMeter (1).isLoudnessActive();
        if (ImGui::MenuItem ("Reset Loudness", nullptr, false, anyLoudness))
            resetAllLoudness();
        tooltip ("Starts a new loudness measurement: clears integrated loudness,\nloudness range and the momentary/short-term maxima");

        ImGui::Separator();

        // Checkboxes keep the tick on the left and leave the menu open while toggling.
        settingsChanged |= ImGui::Checkbox ("Show Tab Bar", &settings.autoHideTabBar);
        tooltip ("Shows the docking tab button (top-left corner)");
        settingsChanged |= ImGui::Checkbox ("Allow Keyboard Input", &settings.allowKeyboardInput);
       #if JUCE_MAC
        tooltip ("Lets the plugin window take keyboard focus, so you can type values\n"
                 "(Cmd+click a slider). Keys are only used while a value is being typed;\n"
                 "otherwise they go to the host.\n\n"
                 "REAPER keeps Cmd+C/V, Space and Return for itself unless\n"
                 "\"Send all keyboard input to plug-in\" is enabled in the FX window menu.\n"
                 "Right-click a slider to copy/paste without it.");
       #else
        tooltip ("Lets the plugin window take keyboard focus, so you can type values\n"
                 "(Ctrl+click a slider). Keys are only used while a value is being typed;\n"
                 "otherwise they go to the host.\n\n"
                 "REAPER keeps Ctrl+C/V, Space and Return for itself unless\n"
                 "\"Send all keyboard input to plug-in\" is enabled in the FX window menu.\n"
                 "Right-click a slider to copy/paste without it.");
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
                row ("Click meter", "Reset holds and peak/RMS maxima");
                row ("Right-click meter", "Reset holds / reset loudness");
                row (typeValue, "Type a value");
                row ("Enter / Esc", "Apply / cancel a typed value");
                row (copyPaste, "Copy / paste a typed value");
                row ("Right-click slider", "Copy / paste / reset a value");
                ImGui::EndTable();
            }
            ImGui::Spacing();
            ImGui::TextDisabled ("Some hosts keep %s for themselves\n"
                                 "(REAPER: enable \"Send all keyboard input to plug-in\"\n"
                                 "in the FX window menu). The right-click menu always works.", copyPaste);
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
    using sm3::state::MeterSettings;
    using sm3::state::SettingsGroup;
    const ImGuiSliderFlags sliderFlags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat;
    constexpr const char* kDialogName = "Meter Settings";

    // Opened from the menu, but drawn here at window level: a popup drawn inside a menu would
    // disappear as soon as the menu closes.
    if (std::exchange (meterSettingsRequested, false))
        ImGui::OpenPopup (kDialogName);

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos (viewport->GetCenter(), ImGuiCond_Appearing, ImVec2 (0.5f, 0.5f));
    // Fixed width (height follows the content): the dialog doesn't change width when switching tabs.
    const float dialogWidth = ImGui::GetFontSize() * 28.0f;
    ImGui::SetNextWindowSizeConstraints (ImVec2 (dialogWidth, 0.0f), ImVec2 (dialogWidth, FLT_MAX));

    // A regular (non-modal) popup: a click anywhere outside closes it, like a menu. ImGui
    // closes it at the end of the frame in which the click happened, and during that frame the
    // windows underneath are not hoverable, so the dismissing click never reaches the meters.
    if (! ImGui::BeginPopup (kDialogName, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;

    auto tooltip = [] (const char* text) { itemTooltip (text); };
    auto checkbox = [&settingsChanged, &tooltip] (const char* label, bool& value, const char* tip)
    {
        settingsChanged |= ImGui::Checkbox (label, &value);
        if (tip != nullptr)
            tooltip (tip);
    };

    // Title bar: name on the left, "Reset All" on the right.
    {
        const char* resetAll = "Reset All";
        const float x = rightAlignedX (ImGui::CalcTextSize (resetAll).x + 2.0f * ImGui::GetStyle().FramePadding.x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted (kDialogName);
        ImGui::SameLine (x);
        if (ImGui::Button (resetAll))
        {
            settings.resetMeterSettings();
            settingsChanged = true;
        }
        tooltip ("Resets every setting on every tab of this dialog");
    }
    ImGui::Separator();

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

    // Slider row: title, then the slider in the controls' column.
    const float sliderWidth = ImGui::GetFontSize() * 14.0f;
    auto sliderRow = [&] (const char* title)
    {
        settingRow (title);
        ImGui::SetNextItemWidth (sliderWidth);
    };

    const MeterSettings defaults;
    SettingsGroup activeTab = SettingsGroup::Display;

    // Tabs in alphabetical order.

    if (ImGui::BeginTabBar ("##meterSettingsTabs"))
    {
        //======================================================================================
        if (ImGui::BeginTabItem ("Display"))
        {
            activeTab = SettingsGroup::Display;
            static constexpr const char* kRates[] = { "Display", "30", "60", "120" };
            static_assert (std::size (kRates) == std::size (MeterSettings::kFrameRateChoices));
            int rate = 0;
            for (int i = 0; i < IM_ARRAYSIZE (kRates); ++i)
                if (MeterSettings::kFrameRateChoices[i] == settings.frameRateCap)
                    rate = i;
            if (buttonSelector ("Frame rate (fps)", rate, kRates, IM_ARRAYSIZE (kRates)))
            {
                settings.frameRateCap = MeterSettings::kFrameRateChoices[rate];
                settingsChanged = true;
            }
            tooltip ("Limits how often the meters are redrawn, to save CPU/GPU.\n"
                     "Display: every screen refresh (a cap above the display's\n"
                     "refresh rate has no effect). Readings are not affected:\n"
                     "peaks between frames are kept and holds are timed in seconds.");
            ImGui::EndTabItem();
        }

        //======================================================================================
        if (ImGui::BeginTabItem ("Holds"))
        {
            activeTab = SettingsGroup::Holds;
            ImGui::SeparatorText ("Hold indicators");
            checkbox ("Peak", settings.holdPeak, "Line at the recent peak");
            ImGui::SameLine();
            checkbox ("RMS", settings.holdRms, "Line at the recent RMS");
            ImGui::SameLine();
            checkbox ("Loudness bar", settings.holdLoudness, "Line at the recent loudness bar maximum");

            if (! settings.independentHolds)
            {
                settingsChanged |= holdSelector ("Hold time", settings.holdSeconds);
                tooltip ("How long a hold line stays before it falls.\nInf: until reset (click the meter).");
            }

            if (ImGui::Checkbox ("Independent hold times", &settings.independentHolds))
            {
                settingsChanged = true;
                if (settings.independentHolds) // start from the master time
                    settings.holdPeakSeconds = settings.holdRmsSeconds = settings.holdLoudnessSeconds = settings.holdSeconds;
            }
            tooltip ("One hold time per measurement instead of one for all");

            if (settings.independentHolds)
            {
                if (ImGui::CollapsingHeader ("Peak hold", ImGuiTreeNodeFlags_DefaultOpen))
                    settingsChanged |= holdSelector ("Hold time##peak", settings.holdPeakSeconds);
                if (ImGui::CollapsingHeader ("RMS hold", ImGuiTreeNodeFlags_DefaultOpen))
                    settingsChanged |= holdSelector ("Hold time##rms", settings.holdRmsSeconds);
                if (ImGui::CollapsingHeader ("Loudness hold", ImGuiTreeNodeFlags_DefaultOpen))
                    settingsChanged |= holdSelector ("Hold time##loudness", settings.holdLoudnessSeconds);
            }
            ImGui::EndTabItem();
        }

        //======================================================================================
        if (ImGui::BeginTabItem ("Measurement"))
        {
            activeTab = SettingsGroup::Measurement;
            ImGui::SeparatorText ("RMS");

            static constexpr const char* kModes[] = { "Sliding window", "Exponential" };
            int mode = static_cast<int> (settings.rmsMode);
            if (buttonSelector ("Mode", mode, kModes, IM_ARRAYSIZE (kModes)))
            {
                settings.rmsMode = static_cast<sm3::dsp::RmsMode> (mode);
                settingsChanged = true;
            }
            tooltip ("Sliding window: the true RMS of the last window length of audio.\n"
                     "Exponential: a smoothed (one-pole) RMS; the window length is the\n"
                     "time constant. Uses no history, decays smoothly, but older audio\n"
                     "never fully drops out and transients read lower.");

            sliderRow ("Window");
            settingsChanged |= ImGui::SliderFloat ("##Window", &settings.rmsWindowMs, LevelMeter::kMinWindowMs,
                                                   LevelMeter::kMaxWindowMs, "%.1f ms", sliderFlags | ImGuiSliderFlags_Logarithmic);
            valueMenu ("##rmsWindowMenu", settings.rmsWindowMs, LevelMeter::kMinWindowMs, LevelMeter::kMaxWindowMs, defaults.rmsWindowMs, "%.1f");
            tooltip ("RMS integration time");

            if (settings.rmsMode == sm3::dsp::RmsMode::SlidingWindow)
            {
                static constexpr const char* kHistories[] = { "Exact", "1 ms blocks" };
                int history = static_cast<int> (settings.rmsHistory);
                if (buttonSelector ("History", history, kHistories, IM_ARRAYSIZE (kHistories)))
                {
                    settings.rmsHistory = static_cast<sm3::dsp::RmsHistory> (history);
                    settingsChanged = true;
                }
                tooltip ("Exact: keeps every sample of the window (sample-accurate window).\n"
                         "1 ms blocks: keeps 1 ms sums; the window is a whole number of\n"
                         "milliseconds and moves in 1 ms steps. Much less memory, same\n"
                         "result for steady signals.");

                const bool exactMissing = settings.rmsHistory == sm3::dsp::RmsHistory::Exact
                    && (! audioProcessor.getMeter (0).getLevel().isExactHistoryAvailable()
                        || ! audioProcessor.getMeter (1).getLevel().isExactHistoryAvailable());
                if (exactMissing)
                    ImGui::TextDisabled ("Too many channels at this sample rate for an exact\n"
                                         "history: using 1 ms blocks.");
            }

            ImGui::SeparatorText ("True Peak and Loudness");
            if (ImGui::BeginTable ("##perMeter", 3, ImGuiTableFlags_SizingFixedFit))
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex (1); ImGui::TextUnformatted ("Input");
                ImGui::TableSetColumnIndex (2); ImGui::TextUnformatted ("Output");

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex (0); ImGui::TextUnformatted ("True peak");
                tooltip ("4x oversampled peak (ITU-R BS.1770), in dBTP.\n"
                         "Replaces the sample peak in the bars and readouts.");
                ImGui::TableSetColumnIndex (1); checkbox ("##tpIn", settings.truePeakInput, nullptr);
                ImGui::TableSetColumnIndex (2); checkbox ("##tpOut", settings.truePeakOutput, nullptr);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex (0); ImGui::TextUnformatted ("Loudness (LUFS)");
                tooltip ("Momentary, short-term and integrated loudness and loudness range\n"
                         "(ITU-R BS.1770 / EBU R128).");
                ImGui::TableSetColumnIndex (1); checkbox ("##lufsIn", settings.loudnessInput, nullptr);
                ImGui::TableSetColumnIndex (2); checkbox ("##lufsOut", settings.loudnessOutput, nullptr);
                ImGui::EndTable();
            }

            checkbox ("Mono as dual mono", settings.monoAsDualMono,
                      "Measures a mono signal as if it were played on two speakers\n"
                      "(+3 dB, EBU Tech 3341 / 3343). Off: BS.1770 as written\n"
                      "(one channel, weight 1).");
            ImGui::EndTabItem();
        }

        //======================================================================================
        if (ImGui::BeginTabItem ("Playback"))
        {
            activeTab = SettingsGroup::Playback;
            ImGui::SeparatorText ("When playback starts");
            checkbox ("Reset holds", settings.resetHoldsOnPlayback,
                      "Clears holds and peak/RMS maxima each time the host starts playing");
            checkbox ("Reset loudness", settings.resetLoudnessOnPlayback,
                      "Starts a new integrated loudness / LRA measurement each time\n"
                      "the host starts playing. Off: integrate until reset by hand.");
            ImGui::Spacing();
            if (ImGui::Button ("Reset Loudness Now"))
                resetAllLoudness();
            ImGui::EndTabItem();
        }

        //======================================================================================
        if (ImGui::BeginTabItem ("Readouts"))
        {
            activeTab = SettingsGroup::Readouts;
            ImGui::SeparatorText ("Level");
            checkbox ("Peak", settings.showPeakReadout, "Highest peak since the last reset (dBTP when true peak is on)");
            checkbox ("RMS", settings.showRmsReadout, "Highest RMS since the last reset");
            checkbox ("Per-channel values", settings.perChannelReadouts,
                      "Current peak and RMS under each channel bar,\nwhen the bars are wide enough for the text");

            ImGui::SeparatorText ("Loudness");
            checkbox ("Momentary (M)", settings.showMomentary, "400 ms loudness");
            checkbox ("Short-term (S)", settings.showShortTerm, "3 s loudness");
            checkbox ("Integrated (I)", settings.showIntegrated, "Gated loudness since the last loudness reset");
            checkbox ("Loudness range (LRA)", settings.showRange,
                      "Spread of short-term loudness since the last loudness reset\n(EBU Tech 3342), in LU");
            checkbox ("Show maximum", settings.showLoudnessMax,
                      "Adds the highest momentary / short-term value since the last\nloudness reset, in brackets");

            static constexpr const char* kBars[] = { "Off", "Momentary", "Short-term", "Integrated" };
            int bar = static_cast<int> (settings.loudnessBar);
            if (buttonSelector ("Loudness bar", bar, kBars, IM_ARRAYSIZE (kBars)))
            {
                settings.loudnessBar = static_cast<sm3::state::LoudnessBar> (bar);
                settingsChanged = true;
            }
            tooltip ("Extra bar next to the channels, on the same dB scale\n"
                     "(LUFS values read as dB): momentary (M), short-term (S)\n"
                     "or integrated (I) loudness. Labelled with the letter\n"
                     "when channel labels are on.");

            ImGui::SeparatorText ("Channels");
            checkbox ("Channel labels", settings.showChannelLabels,
                      "Channel names under the bars (L, R, C, Lfe, Ls, ...),\nwhen they fit");
            ImGui::EndTabItem();
        }

        //======================================================================================
        if (ImGui::BeginTabItem ("Scale"))
        {
            activeTab = SettingsGroup::Scale;
            // Min/max can't cross: each slider is bounded by the other.
            const float minLimit = settings.range.maxDb - MeterRange::kMinSpanDb;
            sliderRow ("Minimum");
            settingsChanged |= ImGui::SliderFloat ("##Minimum", &settings.range.minDb, MeterRange::kLowestMinDb, minLimit, "%.1f dB", sliderFlags);
            valueMenu ("##minMenu", settings.range.minDb, MeterRange::kLowestMinDb, minLimit, std::min (defaults.range.minDb, minLimit), "%.1f");
            tooltip ("Bottom of the meter scale");

            const float maxLimit = settings.range.minDb + MeterRange::kMinSpanDb;
            sliderRow ("Maximum");
            settingsChanged |= ImGui::SliderFloat ("##Maximum", &settings.range.maxDb, maxLimit, MeterRange::kHighestMaxDb, "%.1f dB", sliderFlags);
            valueMenu ("##maxMenu", settings.range.maxDb, maxLimit, MeterRange::kHighestMaxDb, std::max (defaults.range.maxDb, maxLimit), "%.1f");
            tooltip ("Top of the meter scale");

            sliderRow ("Skew");
            settingsChanged |= ImGui::SliderFloat ("##Skew", &settings.range.skew, MeterRange::kMinSkew,
                                                   MeterRange::kMaxSkew, "%.2f", sliderFlags | ImGuiSliderFlags_Logarithmic);
            valueMenu ("##skewMenu", settings.range.skew, MeterRange::kMinSkew, MeterRange::kMaxSkew, defaults.range.skew, "%.2f");
            tooltip ("Scale non-linearity. 1 = linear in dB;\nabove 1 gives more room to loud levels, below 1 to quiet ones.");

            int tickStep = static_cast<int> (settings.tickStepDb);
            sliderRow ("Tick Step");
            if (ImGui::SliderInt ("##Tick Step", &tickStep, 1, 12, "%d dB", sliderFlags))
            {
                settings.tickStepDb = static_cast<float> (tickStep);
                settingsChanged = true;
            }
            valueMenu ("##tickMenu", settings.tickStepDb, 1.0f, 12.0f, defaults.tickStepDb, "%.0f");
            tooltip ("Interval of the scale ticks and labels.\n"
                     "Where the scale is compressed, labels that would overlap\nare left out; their ticks remain.");
            settings.tickStepDb = std::round (settings.tickStepDb);

            checkbox ("Show Scale Values", settings.showTickLabels, "Shows the dB values next to the scale");

            sliderRow ("Value size");
            settingsChanged |= ImGui::SliderFloat ("##Value size", &settings.scaleTextPercent, MeterSettings::kMinScaleTextPercent,
                                                   MeterSettings::kMaxScaleTextPercent, "%.0f %%", sliderFlags);
            valueMenu ("##valueSizeMenu", settings.scaleTextPercent, MeterSettings::kMinScaleTextPercent,
                       MeterSettings::kMaxScaleTextPercent, defaults.scaleTextPercent, "%.0f");
            tooltip ("Size of the dB values on the scale (and of the channel labels).\n"
                     "Larger values make the scale take more width.");
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::Spacing();
    ImGui::Separator();

    if (ImGui::Button ("Reset to Defaults"))
    {
        settings.resetGroup (activeTab);
        settingsChanged = true;
    }
    tooltip ("Resets the settings on this tab");
    ImGui::SameLine();
    // Escape closes the dialog unless it is cancelling a typed value or a context menu is open.
    if (ImGui::Button ("Close") || (ImGui::IsWindowFocused() && ! ImGui::IsAnyItemActive() && ImGui::IsKeyPressed (ImGuiKey_Escape, false)))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
}
