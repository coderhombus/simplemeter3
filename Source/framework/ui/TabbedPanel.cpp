#include "TabbedPanel.h"

#include "framework/ui/Scoped.h"
#include "third_party/imgui/imgui.h"

namespace asx::fw::ui
{
void TabbedPanel::add (PanelTab& tab)
{
    tabs.push_back ({ &tab, std::string (tab.label()) + "###" + tab.id() });
    selectionRestored = false;
}

bool TabbedPanel::draw (PanelContext& context, const ImVec2& size, std::string& selectedId)
{
    bool changed = false;
    const Child panel ("##tabbedPanel", size, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
    if (! panel)
        return false;

    // Restore the saved selection: ImGui applies SetSelected on a later frame than the one it
    // was asked on, so until the saved tab is actually shown, a different tab being drawn is
    // not a choice by the user and must not overwrite `selectedId`.
    bool restoring = false;
    if (! selectionRestored)
    {
        for (const auto& entry : tabs)
            restoring |= selectedId == entry.tab->id();
        selectionRestored = ! restoring; // nothing to restore (no saved tab, or it was removed)
    }

    if (ImGui::BeginTabBar ("##tabs", ImGuiTabBarFlags_FittingPolicyScroll))
    {
        for (const auto& entry : tabs)
        {
            const bool isSaved = selectedId == entry.tab->id();
            if (! ImGui::BeginTabItem (entry.imguiLabel.c_str(), nullptr, restoring && isSaved ? ImGuiTabItemFlags_SetSelected : 0))
                continue;

            if (restoring)
            {
                if (isSaved)
                    selectionRestored = true;
            }
            else if (! isSaved) // the user picked another tab (only then: no allocation per frame)
            {
                selectedId = entry.tab->id();
                changed = true;
            }

            const ScopedId id (entry.tab->id());
            if (const Child content { "##content", ImGui::GetContentRegionAvail() })
                entry.tab->draw (context);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    return changed;
}
} // namespace asx::fw::ui
