#include "PluginEditor.h"

#include "imgui/core/imgui.h"
#include "imgui/core/imgui_impl_opengl3.h"
#include "imgui/core/imgui_internal.h" // ImGuiDockNodeFlags_NoTabBar
#include "imgui/implot/implot.h"
#include "ui/ImGuiJuceInput.h"

#include <algorithm>

namespace
{
constexpr float kFontSize = 16.0f * 0.9f; // logical pixels; ImGui rasterises at the framebuffer scale
constexpr float kMeterWidth = 120.0f;
constexpr float kRackBottomHeight = 120.0f;
const ImVec2 kMainWindowMinSize { 364.0f, 280.0f }; // fits inside the editor's minimum size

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
    glContext.setComponentPaintingEnabled (false); // no JUCE child components to paint
    glContext.setContinuousRepainting (true);
    glContext.setSwapInterval (1);
    glContext.attachTo (*this);
}

Simplemeter3AudioProcessorEditor::~Simplemeter3AudioProcessorEditor()
{
    glContext.detach(); // stops rendering; calls openGLContextClosing() if the renderer was initialised
    jassert (! rendererInitialised);

    input.reset();
    ImPlot::DestroyContext (implotContext);
    ImGui::DestroyContext (imguiContext);
}

void Simplemeter3AudioProcessorEditor::resized()
{
    displayWidth.store (getWidth(), std::memory_order_relaxed);
    displayHeight.store (getHeight(), std::memory_order_relaxed);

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

    input->newFrame (static_cast<float> (displayWidth.load (std::memory_order_relaxed)),
                     static_cast<float> (displayHeight.load (std::memory_order_relaxed)),
                     static_cast<float> (glContext.getRenderingScale()));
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
        if (ImGui::BeginMenuBar())
        {
            drawSettingsMenu (settings, settingsChanged);

            if (ImGui::BeginMenu ("Help"))
            {
                if (ImGui::BeginTable ("MouseTable", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg))
                {
                    auto row = [] (const char* action, const char* effect)
                    {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex (0);
                        ImGui::TextUnformatted (action);
                        ImGui::TableSetColumnIndex (1);
                        ImGui::TextUnformatted (effect);
                    };
                   #if JUCE_MAC
                    row ("Cmd + Click slider", "Type a value");
                   #else
                    row ("Ctrl + Click slider", "Type a value");
                   #endif
                    row ("Click max readout", "Reset peak/RMS hold");
                    ImGui::EndTable();
                }
                ImGui::EndMenu();
            }
            ImGui::EndMenuBar();
        }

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

void Simplemeter3AudioProcessorEditor::drawSettingsMenu (sm3::state::MeterSettings& settings, bool& settingsChanged)
{
    using sm3::dsp::LevelMeter;
    using sm3::dsp::MeterRange;
    const ImGuiSliderFlags sliderFlags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat;

    if (! ImGui::BeginMenu ("Settings"))
        return;

    if (ImGui::MenuItem ("Show Tab Bar", nullptr, settings.autoHideTabBar))
    {
        settings.autoHideTabBar = ! settings.autoHideTabBar;
        settingsChanged = true;
    }
    if (ImGui::MenuItem ("Allow Keyboard Input", nullptr, settings.allowKeyboardInput))
    {
        settings.allowKeyboardInput = ! settings.allowKeyboardInput;
        settingsChanged = true;
    }

    if (ImGui::Button ("-> Meters", { -1, 0 }))
        meterSettingsOpen = true;
    if (meterSettingsOpen)
        ImGui::OpenPopup ("Meter Settings");

    if (ImGui::BeginPopupModal ("Meter Settings", &meterSettingsOpen))
    {
        auto tooltip = [] (const char* text) { if (ImGui::IsItemHovered()) ImGui::SetTooltip ("%s", text); };

        static constexpr const char* kModes[] = { "Sliding window", "Exponential" };
        int mode = static_cast<int> (settings.rmsMode);
        if (ImGui::Combo ("RMS Mode", &mode, kModes, IM_ARRAYSIZE (kModes)))
        {
            settings.rmsMode = static_cast<sm3::dsp::RmsMode> (mode);
            settingsChanged = true;
        }
        tooltip ("Sliding window: true RMS over the window. Exponential: the window is the time constant.");

        settingsChanged |= ImGui::Checkbox ("Meter Values", &settings.showTickLabels);
        tooltip ("Shows the dB values on the meter scale");

        settingsChanged |= ImGui::SliderFloat ("RMS Window", &settings.rmsWindowMs, LevelMeter::kMinWindowMs,
                                               LevelMeter::kMaxWindowMs, "%.1f ms", sliderFlags);
        tooltip ("RMS integration time in milliseconds");

        settingsChanged |= ImGui::SliderFloat ("Skew Factor", &settings.range.skew, MeterRange::kMinSkew,
                                               MeterRange::kMaxSkew, "%.1f", sliderFlags);
        tooltip ("Meter non-linearity");

        // Min/max sliders can't cross: each is bounded by the other.
        settingsChanged |= ImGui::SliderFloat ("Meter Min", &settings.range.minDb, MeterRange::kLowestMinDb,
                                               settings.range.maxDb - MeterRange::kMinSpanDb, "%.1f dB", sliderFlags);
        tooltip ("Bottom of the meter scale");

        settingsChanged |= ImGui::SliderFloat ("Meter Max", &settings.range.maxDb, settings.range.minDb + MeterRange::kMinSpanDb,
                                               MeterRange::kHighestMaxDb, "%.1f dB", sliderFlags);
        tooltip ("Top of the meter scale");

        int tickStep = static_cast<int> (settings.tickStepDb);
        if (ImGui::SliderInt ("Tick Step", &tickStep, 1, 12, "%d dB", sliderFlags))
        {
            settings.tickStepDb = static_cast<float> (tickStep);
            settingsChanged = true;
        }
        tooltip ("Meter tick interval in dB");

        ImGui::EndPopup();
    }

    ImGui::EndMenu();
}
