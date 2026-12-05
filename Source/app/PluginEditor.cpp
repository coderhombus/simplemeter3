#include "PluginEditor.h"

#include "app/MainMenuBar.h"
#include "app/PluginIdentity.h"
#include "app/PluginProcessor.h"
#include "framework/ui/MainWindow.h"
#include "framework/ui/Scoped.h"
#include "framework/ui/SettingsEdit.h"
#include "meter/MeterSection.h"
#include "third_party/imgui/imgui.h"

#include <algorithm>

namespace asx::app
{
namespace
{
constexpr float kFontSize = 16.0f * 0.9f; // logical pixels; ImGui rasterises at the framebuffer scale
const ImVec2 kMainWindowMinSize { 364.0f, 280.0f }; // fits inside the editor's minimum size

/** Where the panels go in the main window's content area. */
struct Layout
{
    static constexpr float kMeterWidth = 120.0f; // fixed: more channels make the bars narrower, not the meter wider
    static constexpr float kBottomHeight = 120.0f;

    ImVec2 meter, centre, bottom;

    static Layout compute (const ImVec2& available)
    {
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        const float topHeight = std::max (1.0f, available.y - (kBottomHeight + padding.y));
        const float centreWidth = std::max (1.0f, available.x - 2.0f * kMeterWidth - 4.0f * padding.x);
        return { { kMeterWidth, topHeight }, { centreWidth, topHeight }, { 0.0f, kBottomHeight } };
    }
};

fw::EditorOptions editorOptions (const PluginProcessor& processor)
{
    const auto settings = processor.getSettings();
    fw::EditorOptions options;
    options.width = settings.editorWidth;
    options.height = settings.editorHeight;
    options.minWidth = meter::MeterSettings::kMinEditorWidth;
    options.minHeight = meter::MeterSettings::kMinEditorHeight;
    options.maxWidth = options.maxHeight = meter::MeterSettings::kMaxEditorSize;
    options.fontData = BinaryData::RobotoVariableFont_wdthwght_ttf;
    options.fontDataSize = BinaryData::RobotoVariableFont_wdthwght_ttfSize;
    options.fontSize = kFontSize;
    options.savedLayout = processor.getGuiLayout();
    options.keyboardFocus = settings.allowKeyboardInput;
    // Resize diagnostics, e.g. SIMPLEMETER3_FRAME_LOG=/tmp/frames.log (prefix: PluginIdentity.h)
    options.frameLogPath = identity::environmentVariable ("FRAME_LOG");
    return options;
}
} // namespace

//==============================================================================
PluginEditor::PluginEditor (PluginProcessor& p)
    : ImGuiEditorHost (p, editorOptions (p)), processor (p), meterUi (p.getMeters())
{
    setFrameRateCap (p.getSettings().frameRateCap);
    startRendering(); // last: drawFrame() may run from here on
}

PluginEditor::~PluginEditor()
{
    stopRendering(); // first: no frame may run while members are destroyed
}

void PluginEditor::editorResized (int width, int height)
{
    processor.updateSettings ([width, height] (meter::MeterSettings& s) {
        s.editorWidth = width;
        s.editorHeight = height;
    });
}

void PluginEditor::layoutChanged (const juce::String& iniText)
{
    processor.setGuiLayout (iniText);
}

//==============================================================================
void PluginEditor::drawFrame()
{
    fw::ui::SettingsEdit<meter::MeterSettings> edit { processor.getSettings() };

    if (const fw::ui::MainWindow window { identity::mainWindowTitle(), edit.value.autoHideTabBar, kMainWindowMinSize })
    {
        drawMainMenuBar (edit, meterUi);
        meterUi.drawDialogs (edit);

        const auto layout = Layout::compute (ImGui::GetContentRegionAvail());
        meterUi.drawMeter (meter::MeterSection::input, layout.meter, edit.value);
        ImGui::SameLine();
        drawCentrePanel (layout.centre);
        ImGui::SameLine();
        meterUi.drawMeter (meter::MeterSection::output, layout.meter, edit.value);
        drawBottomPanel (layout.bottom);
    }

    setKeyboardInputAllowed (edit.value.allowKeyboardInput);
    setFrameRateCap (edit.value.frameRateCap);

    if (edit.changed)
    {
        processor.updateSettings ([&edit] (meter::MeterSettings& s) {
            const int w = s.editorWidth, h = s.editorHeight; // owned by editorResized() on the message thread
            s = edit.value;
            s.editorWidth = w;
            s.editorHeight = h;
        });
    }
}

void PluginEditor::drawCentrePanel (const ImVec2& size)
{
    const fw::ui::Child child ("##centre", size, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar);
}

void PluginEditor::drawBottomPanel (const ImVec2& size)
{
    // Bottom-panel controls go here in the next stage (see the architecture proposal).
    const fw::ui::Child child ("##bottom", size, ImGuiChildFlags_Borders);
}
} // namespace asx::app
