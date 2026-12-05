#include "ControlPanel.h"

#include "framework/ui/ParameterControls.h"
#include "framework/ui/Scoped.h"
#include "third_party/imgui/imgui.h"

namespace asx::fw::ui
{
ParameterGroup::ParameterGroup (std::string title, std::vector<Item> itemsToUse, float widthInFontSizesToUse)
    : titleText (std::move (title)), items (std::move (itemsToUse)), width (widthInFontSizesToUse)
{
}

void ParameterGroup::draw (ParameterControls& controls)
{
    for (const auto& item : items)
    {
        switch (item.kind)
        {
            case Kind::knob:
            {
                const float size = ImGui::GetFontSize() * 3.2f;
                ImGui::SetCursorPosX ((ImGui::GetWindowWidth() - size) * 0.5f);
                controls.knob (item.parameterId, size);
                break;
            }
            case Kind::slider: controls.slider (item.parameterId, ImGui::GetContentRegionAvail().x); break;
            case Kind::toggle: controls.toggle (item.parameterId); break;
            case Kind::choice: controls.choice (item.parameterId); break;
        }
    }
}

void ControlPanel::draw (ParameterControls& controls, const ImVec2& size)
{
    const Child panel ("##controlPanel", size, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    if (! panel)
        return;

    const float height = ImGui::GetContentRegionAvail().y;
    for (size_t i = 0; i < groups.size(); ++i)
    {
        auto& group = *groups[i];
        if (i > 0)
            ImGui::SameLine();

        const ScopedId id (static_cast<int> (i));
        const Child child ("##group", ImVec2 (group.widthInFontSizes() * ImGui::GetFontSize(), height),
                           ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
        if (! child)
            continue;

        // Title, centred.
        const float titleWidth = ImGui::CalcTextSize (group.title()).x;
        ImGui::SetCursorPosX ((ImGui::GetWindowWidth() - titleWidth) * 0.5f);
        ImGui::TextDisabled ("%s", group.title());
        group.draw (controls);
    }
}
} // namespace asx::fw::ui
