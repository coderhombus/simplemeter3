/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
Simplemeter3AudioProcessorEditor::Simplemeter3AudioProcessorEditor (Simplemeter3AudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setOpaque(false); // avoids the obligation to implement paint() that fills the background.
    setWantsKeyboardFocus(true); // allows host to capture keyboard focus
    setResizable(true, true);
    setResizeLimits(400, 300, 4096, 4096); // prevents crashing when resizing so small elements can't be drawn anymore - more dynamic definition
    // set up opengl context
    glctx.setOpenGLVersionRequired(juce::OpenGLContext::openGL3_2);
    glctx.setRenderer(this);
    glctx.attachTo(*this);
    glctx.setSwapInterval(1);
    glctx.setContinuousRepainting(true);

    setSize(768, 512);
}

Simplemeter3AudioProcessorEditor::~Simplemeter3AudioProcessorEditor()
{
    glctx.detach();
}

//==============================================================================
void Simplemeter3AudioProcessorEditor::newOpenGLContextCreated() {
    IMGUI_CHECKVERSION();
    // NOTE:
    // since JUCE 7.0.3, multiple opengl contexts (even from
    // different plugin instances) will share the same opengl
    // thread, we need to store the context and explicitly
    // switch back before rendering
    //   newOpenGLContextCreated - opengl thread (shared)
    //   renderOpenGL            - opengl thread (shared)
    //   openGLContextClosing    - main thread
    // JUCE 7.0.2 and before: dedicated thread per opengl
    // context. storing context is optional with thread_local.
    //   newOpenGLContextCreated - opengl thread
    //   renderOpenGL            - opengl thread
    //   openGLContextClosing    - opengl thread
    imgui_ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(imgui_ctx);

    implot_ctx = ImPlot::CreateContext();
    ImPlot::SetCurrentContext(implot_ctx);
    
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    
    // Load Font
    
    float scale = getDesktopScaleFactor();

    ImFontConfig fontConfig;
    fontConfig.FontDataOwnedByAtlas = false; // prevents free-ing the font on removing the plugin
    fontConfig.OversampleH = 3;
    fontConfig.OversampleV = 3;
    fontConfig.PixelSnapH = false;

    ImFont* mainFont = io.Fonts->AddFontFromMemoryTTF(
        (void*)BinaryData::RobotoVariableFont_wdthwght_ttf,
        BinaryData::RobotoVariableFont_wdthwght_ttfSize,
        16.0f * scale * 0.9f,                 // font size in pixels
        &fontConfig
    );

    // make it default
    io.FontDefault = mainFont;
    
    // ---- CREATE JUCE/Platform BACKEND ON THE MESSAGE THREAD ----
    // The backend's constructor registers mouse/key listeners and requires the Message Thread.
    juce::MessageManager::callSync([this]()
    {
        // run on message thread
        imguiBackend = std::make_unique<ImGui_Juce_Backend>(*this, glctx, *imgui_ctx, 1.0f, true);
    });
    ImGui_ImplOpenGL3_Init(juce::OpenGLHelpers::getGLSLVersionString().toRawUTF8());
    
    // Default theme AFTER backend initialization
    ImGui::StyleColorsDark();
    // Safe: restore dock layout after theme + backend
    loadLayout();
}

void Simplemeter3AudioProcessorEditor::renderOpenGL() {
    if (!imgui_ctx)
           return;
    using namespace juce::gl;

    ImGui::SetCurrentContext(imgui_ctx);
    ImPlot::SetCurrentContext(implot_ctx);

    
    // call the backend instance NewFrame (class method) — NOT a global function
    if (imguiBackend)
        imguiBackend->NewFrame();
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    drawImGui();
    if (enableMetricsWindow) ImGui::ShowMetricsWindow();
    if (enableStyleWindow)   ImGui::ShowStyleEditor();

    ImGui::Render();

    juce::OpenGLHelpers::clear(juce::Colours::black);

    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    ImGuiIO &io = ImGui::GetIO();
   
    if (io.WantSaveIniSettings) {
        saveLayout();
        io.WantSaveIniSettings = false;
    }
}

void Simplemeter3AudioProcessorEditor::openGLContextClosing()
{
    if (imgui_ctx != nullptr)
    {
        ImGui::SetCurrentContext(imgui_ctx);
        ImPlot::SetCurrentContext(implot_ctx);

        saveLayout();

        // Shutdown renderer backend first
        ImGui_ImplOpenGL3_Shutdown();

        // Release JUCE backend wrapper
        imguiBackend.reset();
        
        ImGui::SetCurrentContext(nullptr);
        ImPlot::SetCurrentContext(nullptr);

        // Destroy the ImGui context (only once!)
        ImGui::DestroyContext(imgui_ctx);
        ImPlot::DestroyContext(implot_ctx);
        
        imgui_ctx = nullptr;
        implot_ctx = nullptr;
    }
}

void Simplemeter3AudioProcessorEditor::drawImGui()
{
    ImGuiSliderFlags  sliderFlags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat;
    ImGuiWindowFlags  windowFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_MenuBar;
    ImGuiDockNodeFlags  dockFlags = ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoUndocking;

    // Toggles tab bar
    static bool showTabBar = true;
    if (showTabBar) { dockFlags += ImGuiDockNodeFlags_AutoHideTabBar ; } else { dockFlags += ImGuiDockNodeFlags_NoTabBar ;}
    
    // --- Main Dock ---
    ImGuiID dock = ImGui::DockSpaceOverViewport(0, nullptr, dockFlags );
    ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(364, 364));
    
    
    if (!ImGui::Begin("Default · Main", nullptr, windowFlags ))
    {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    // --- Menu Bar ---
    
    
    if (ImGui::BeginMenuBar())
    {
        if (ImGui::BeginMenu("Settings"))
        {
            // Show Tab Bar checkbox-like menu item
            if (ImGui::MenuItem("Show Tab Bar", nullptr, showTabBar))
            {
                showTabBar = !showTabBar;
                // TODO
            }
            
            static bool keyboardInput = getWantsKeyboardFocus();
            if (keyboardInput) {setWantsKeyboardFocus(true) ;} else {setWantsKeyboardFocus(false) ;}
            if (ImGui::MenuItem("Allow Keyboard Input", nullptr, keyboardInput))
            {
                keyboardInput = !keyboardInput;
            }
            
            static bool meterSettingsOpen = false;

            
            if (ImGui::Button("-> Meters", {-1, 0}))
                meterSettingsOpen = true;
            
            // Open popup when needed
            if (meterSettingsOpen)
                ImGui::OpenPopup("Meter Settings");
            
            if (ImGui::BeginPopupModal("Meter Settings", &meterSettingsOpen))
            {
                // Combo: Meter Type and Scale
                {
                    static int meterTypeIndex = 0;
                    static const char* meterTypes[] = { "Peak + RMS", "K -System" };

                    static int scaleIndex = 0;
                    static const char* scaleTypes[] = { "db (linear)", "db (non-linear)" };
                    
                    // Combo: Meter Type
                    ImGui::Combo("Meter Type", &meterTypeIndex, meterTypes, IM_ARRAYSIZE(meterTypes));
                
                    // Combo: Scale
                    ImGui::Combo("Scale", &scaleIndex, scaleTypes, IM_ARRAYSIZE(scaleTypes));
                    
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Sets the meter scale");
                }
                
                // CheckBox: Enable Meter Ticks
                {
                    bool ticksEnabled = audioProcessor.IOMeters[0]->getTicksEnabled();
                    if (ImGui::Checkbox("Meter Values", &ticksEnabled))
                    {
                        for (auto& meter : audioProcessor.IOMeters){
                            meter->setTicksEnabled(ticksEnabled);
                        }
                    }
                        if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Enables meter values");
                }
                
                // Slider: RMS Window
                {
                    float rmsMS = audioProcessor.IOMeters[0]->getRMSWindowSize();
                    if (ImGui::SliderFloat("RMS Window", &rmsMS, 1.0f, 5000.0f, "%.1f ms", sliderFlags ))
                    {
                        for (auto& meter : audioProcessor.IOMeters){
                            meter->setRMSWindowSize(rmsMS);
                            meter->reset();
                        }
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Sets RMS integration time in milliseconds");
                }
                
                // Slider: Skew Factor
                {
                    float skew = audioProcessor.IOMeters[0]->getSkewFactor();
                    if (ImGui::SliderFloat("Skew Factor", &skew, 0.5f, 10.0f, "%.1f", sliderFlags ))
                    {
                        for (auto& meter : audioProcessor.IOMeters){
                            meter->setSkewFactor(skew);
                        }
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Sets meter non-linearity");
                }
                
                // Slider: Meter Min
                {
                    float meterMin = audioProcessor.IOMeters[0]->getMeterMin();
                    if (ImGui::SliderFloat("meterMin", &meterMin, -90.0f, 30.0f, "%.1f dB", sliderFlags ))
                    {
                        for (auto& meter : audioProcessor.IOMeters){
                            meter->setMeterMin(meterMin);
                        }
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Sets meter mininum dB");
                }
                
                // Slider: Meter Max
                {
                    float meterMax = audioProcessor.IOMeters[0]->getMeterMax();
                    if (ImGui::SliderFloat("meterMax", &meterMax, -90.0f, 30.0f, "%.1f dB", sliderFlags ))
                    {
                        for (auto& meter : audioProcessor.IOMeters){
                            meter->setMeterMax(meterMax);
                        }
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Sets meter maxinum dB");
                }
                
                // Slider: Tick Step
                {
                    int tickStep = audioProcessor.IOMeters[0]->getTickStep();
                    if (ImGui::SliderInt("tickStep", &tickStep, 1, 12, "%d dB", sliderFlags ))
                    {
                        for (auto& meter : audioProcessor.IOMeters){
                            meter->setTickStep(tickStep);
                        }
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Sets meter tick interval in dB");
                }
                
                ImGui::EndPopup();
            }
            
            ImGui::EndMenu();
        }
        
        if (ImGui::BeginMenu("Help"))
        {
            if (ImGui::TreeNodeEx("Mouse Modifiers", ImGuiTreeNodeFlags_SpanFullWidth))
            {
                if (ImGui::BeginTable("MouseTable", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg))
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("Shift + Click");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("Reset Value");
                    
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("Cmd + Click");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("Input Value");
                    
//                    ImGui::TableNextRow();
//                    ImGui::TableSetColumnIndex(0);
//                    ImGui::Text("Shift + Drag");
//                    ImGui::TableSetColumnIndex(1);
//                    ImGui::Text("Integers Only");
                    
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("Alt + Drag");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("Fine Control");
                    
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("Shift + Drag");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("Coarse Control");
                    
                    ImGui::EndTable();
                }
                
                ImGui::TreePop();
            }
            
            ImGui::EndMenu();
        }
        
        ImGui::EndMenuBar();
    }
    
    // --- Plugin GUI ---
    
    // Get main window available region
    ImVec2 totalAvail = ImGui::GetContentRegionAvail();
    ImVec2 fp = ImGui::GetStyle().FramePadding;

    float meterWidth = 120.0f;
    float rackBottomHeight = 120.0f;
    
    float remainingHeight = totalAvail.y - (rackBottomHeight + fp.y );
    float remainingWidth  = totalAvail.x - (meterWidth * 2) -(4 * fp.x);
    
    // --- Child Window 1 ---

    if (ImGui::BeginChild("Child Window Left", ImVec2(meterWidth, remainingHeight), true, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar))
    {
        audioProcessor.inputMeter.drawMeter();
        ImGui::EndChild();
    }

    ImGui::SameLine();

    // --- Child Window 2 ---
    
    if (ImGui::BeginChild("Child Window Centre", ImVec2(remainingWidth, remainingHeight), true, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar))
    {
//        float gain = audioProcessor.gain.load(std::memory_order_relaxed);
//        if (ImGui::SliderFloat("gain", &gain, 0, 1, "%.3f", sliderFlags | ImGuiSliderFlags_Logarithmic))
//            audioProcessor.gain.store(gain, std::memory_order_relaxed);
        
        ImGui::EndChild();
        
    }

    ImGui::SameLine();

    // --- Child Window 3 ---
    if (ImGui::BeginChild("Child Window Right", ImVec2(meterWidth, remainingHeight), true, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar ))
    {
        audioProcessor.outputMeter.drawMeter();
        ImGui::EndChild();
    }

    // --- Child Window 6 (full width leftover) ---
    if (ImGui::BeginChild("Child Window Bottom", ImVec2(0, rackBottomHeight), true))
    {
        ImGui::EndChild();
    }

    ImGui::End();
    ImGui::PopStyleVar();
    
}

void Simplemeter3AudioProcessorEditor::saveLayout()
{
  const char *layout = ImGui::SaveIniSettingsToMemory();
  {
    const juce::ScopedLock lk(audioProcessor.guiLayoutLock);
      audioProcessor.guiLayout = juce::String::fromUTF8(layout);
  }
}

void Simplemeter3AudioProcessorEditor::loadLayout()
{
  juce::String layout;
  {
    const juce::ScopedLock lk(audioProcessor.guiLayoutLock);
    layout = audioProcessor.guiLayout;
  }
  if (layout.length() > 0)
    ImGui::LoadIniSettingsFromMemory(layout.toRawUTF8(), layout.getNumBytesAsUTF8());
}
