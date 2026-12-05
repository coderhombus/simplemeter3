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
    static constexpr float kBottomHeight = 148.0f; // tab bar + one row of knobs

    ImVec2 meter, centre, bottom;

    static Layout compute (const ImVec2& available)
    {
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        const float topHeight = std::max (1.0f, available.y - (kBottomHeight + padding.y));
        const float centreWidth = std::max (1.0f, available.x - 2.0f * kMeterWidth - 4.0f * padding.x);
        return { { kMeterWidth, topHeight }, { centreWidth, topHeight }, { 0.0f, kBottomHeight } };
    }
};

fw::EditorOptions editorOptions (PluginProcessor& processor)
{
    using fw::state::EditorState;
    const auto editor = processor.editorState().get();
    fw::EditorOptions options;
    options.width = editor.width;
    options.height = editor.height;
    options.minWidth = EditorState::kMinWidth;
    options.minHeight = EditorState::kMinHeight;
    options.maxWidth = options.maxHeight = EditorState::kMaxSize;
    options.fontData = BinaryData::RobotoVariableFont_wdthwght_ttf;
    options.fontDataSize = BinaryData::RobotoVariableFont_wdthwght_ttfSize;
    options.fontSize = kFontSize;
    options.savedLayout = juce::String::fromUTF8 (editor.layout.c_str());
    options.keyboardFocus = editor.allowKeyboardInput;
    // Resize diagnostics, e.g. SIMPLEMETER3_FRAME_LOG=/tmp/frames.log (prefix: PluginIdentity.h)
    options.frameLogPath = identity::environmentVariable ("FRAME_LOG");
    return options;
}
} // namespace

//==============================================================================
PluginEditor::PluginEditor (PluginProcessor& p)
    : ImGuiEditorHost (p, editorOptions (p)), processor (p), meterUi (p.getMeters()),
      parameterControls (p, parameterGestures())
{
    channelStripUi.addTabsTo (bottomPanel);

    setFrameRateCap (p.meterSettings().get().frameRateCap);
    startRendering(); // last: drawFrame() may run from here on
}

PluginEditor::~PluginEditor()
{
    stopRendering(); // first: no frame may run while members are destroyed
}

void PluginEditor::editorResized (int width, int height)
{
    processor.editorState().update ([width, height] (fw::state::EditorState& s) {
        s.width = width;
        s.height = height;
    });
}

void PluginEditor::layoutChanged (const juce::String& iniText)
{
    processor.editorState().update ([&iniText] (fw::state::EditorState& s) { s.layout = iniText.toStdString(); });
}

//==============================================================================
void PluginEditor::drawFrame()
{
    fw::ui::SettingsEdit<meter::MeterSettings> meterEdit { processor.meterSettings().get() };
    fw::ui::SettingsEdit<fw::state::EditorState> editorEdit { processor.editorState().get() };

    if (const fw::ui::MainWindow window { identity::mainWindowTitle(), editorEdit.value.showTabBar, kMainWindowMinSize })
    {
        drawMainMenuBar (editorEdit, meterUi);
        meterUi.drawDialogs (meterEdit);

        const auto layout = Layout::compute (ImGui::GetContentRegionAvail());
        meterUi.drawMeter (meter::MeterSection::input, layout.meter, meterEdit.value);
        ImGui::SameLine();
        drawCentrePanel (layout.centre);
        ImGui::SameLine();
        meterUi.drawMeter (meter::MeterSection::output, layout.meter, meterEdit.value);
        drawBottomPanel (layout.bottom, editorEdit);
    }

    parameterControls.endFrame();
    setKeyboardInputAllowed (editorEdit.value.allowKeyboardInput);
    setFrameRateCap (meterEdit.value.frameRateCap);

    if (meterEdit.changed)
        processor.meterSettings().set (meterEdit.value);

    if (editorEdit.changed) // only what the frame edits: size and layout are written elsewhere
        processor.editorState().update ([&editorEdit] (fw::state::EditorState& s) {
            s.showTabBar = editorEdit.value.showTabBar;
            s.allowKeyboardInput = editorEdit.value.allowKeyboardInput;
            s.bottomTab = editorEdit.value.bottomTab;
        });
}

void PluginEditor::drawCentrePanel (const ImVec2& size)
{
    const fw::ui::Child child ("##centre", size, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar);
}

void PluginEditor::drawBottomPanel (const ImVec2& size, fw::ui::SettingsEdit<fw::state::EditorState>& editor)
{
    fw::ui::PanelContext context { parameterControls };
    editor.track (bottomPanel.draw (context, size, editor.value.bottomTab));
}
} // namespace asx::app
