#include "EditorMenu.h"

#include <JuceHeader.h>

#include "framework/ui/Scoped.h"
#include "framework/ui/Widgets.h"

namespace asx::fw::ui
{
namespace
{
#if JUCE_MAC
constexpr const char* kTypeValue = "Cmd + Click slider";
constexpr const char* kCopyPaste = "Cmd + C / Cmd + V";
#else
constexpr const char* kTypeValue = "Ctrl + Click slider";
constexpr const char* kCopyPaste = "Ctrl + C / Ctrl + V";
#endif
} // namespace

bool drawEditorPreferenceItems (bool& showTabBar, bool& allowKeyboardInput)
{
    // Checkboxes keep the tick on the left and leave the menu open while toggling.
    bool changed = ImGui::Checkbox ("Show Tab Bar", &showTabBar);
    itemTooltip ("Shows the docking tab button (top-left corner)", ImGuiHoveredFlags_DelayNormal);
    changed |= ImGui::Checkbox ("Allow Keyboard Input", &allowKeyboardInput);
   #if JUCE_MAC
    itemTooltip ("Lets the plugin window take keyboard focus, so you can type values\n"
                 "(Cmd+click a slider). Keys are only used while a value is being typed;\n"
                 "otherwise they go to the host.\n\n"
                 "REAPER keeps Cmd+C/V, Space and Return for itself unless\n"
                 "\"Send all keyboard input to plug-in\" is enabled in the FX window menu.\n"
                 "Right-click a slider to copy/paste without it.", ImGuiHoveredFlags_DelayNormal);
   #else
    itemTooltip ("Lets the plugin window take keyboard focus, so you can type values\n"
                 "(Ctrl+click a slider). Keys are only used while a value is being typed;\n"
                 "otherwise they go to the host.\n\n"
                 "REAPER keeps Ctrl+C/V, Space and Return for itself unless\n"
                 "\"Send all keyboard input to plug-in\" is enabled in the FX window menu.\n"
                 "Right-click a slider to copy/paste without it.", ImGuiHoveredFlags_DelayNormal);
   #endif
    return changed;
}

void drawMouseAndKeyboardHelp (std::span<const ShortcutRow> pluginRows)
{
    const Menu menu ("Mouse & Keyboard");
    if (! menu)
        return;

    if (ImGui::BeginTable ("Shortcuts", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
    {
        auto row = [] (const ShortcutRow& r)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex (0);
            ImGui::TextUnformatted (r.action);
            ImGui::TableSetColumnIndex (1);
            ImGui::TextUnformatted (r.effect);
        };
        for (const auto& r : pluginRows)
            row (r);
        row ({ kTypeValue, "Type a value" });
        row ({ "Enter / Esc", "Apply / cancel a typed value" });
        row ({ kCopyPaste, "Copy / paste a typed value" });
        row ({ "Right-click slider", "Copy / paste / reset a value" });
        ImGui::EndTable();
    }
    ImGui::Spacing();
    ImGui::TextDisabled ("Some hosts keep %s for themselves\n"
                         "(REAPER: enable \"Send all keyboard input to plug-in\"\n"
                         "in the FX window menu). The right-click menu always works.", kCopyPaste);
}

void drawVersionLine()
{
    ImGui::TextDisabled ("%s %s", JucePlugin_Name, JucePlugin_VersionString);
}
} // namespace asx::fw::ui
