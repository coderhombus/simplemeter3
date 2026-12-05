#include "MainMenuBar.h"

#include "framework/ui/EditorMenu.h"
#include "framework/ui/Scoped.h"
#include "meter/ui/MeterUi.h"
#include "third_party/imgui/imgui.h"

namespace asx::app
{
void drawMainMenuBar (fw::ui::SettingsEdit<fw::state::EditorState>& editor, meter::MeterUi& meterUi)
{
    if (! ImGui::BeginMenuBar())
        return;

    if (const fw::ui::Menu settings { "Settings" })
    {
        meterUi.drawMenuItems();
        ImGui::Separator();
        editor.track (fw::ui::drawEditorPreferenceItems (editor.value.showTabBar, editor.value.allowKeyboardInput));
    }

    if (const fw::ui::Menu help { "Help" })
    {
        fw::ui::drawMouseAndKeyboardHelp (meter::MeterUi::shortcutRows());
        ImGui::Separator();
        fw::ui::drawVersionLine();
    }

    ImGui::EndMenuBar();
}
} // namespace asx::app
