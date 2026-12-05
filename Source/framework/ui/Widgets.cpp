#include "Widgets.h"

#include "framework/imgui/ImGuiJuceInput.h"
#include "third_party/imgui/imgui_internal.h" // ImGui::FindRenderedTextEnd
#include "framework/ui/Scoped.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace asx::fw::ui
{
void itemTooltip (const char* text, ImGuiHoveredFlags delay)
{
    if (! ImGui::IsItemHovered (delay))
        return;
    ImGui::BeginTooltip();
    ImGui::TextUnformatted (text);
    ImGui::EndTooltip();
}

bool checkbox (const char* label, bool& value, const char* tooltip)
{
    const bool changed = ImGui::Checkbox (label, &value);
    if (tooltip != nullptr)
        itemTooltip (tooltip);
    return changed;
}

bool buttonSelector (const char* id, int& selected, const char* const* options, int numOptions)
{
    bool changed = false;
    const ScopedId scopedId (id);
    const ScopedStyleVar spacing (ImGuiStyleVar_ItemSpacing, ImVec2 (1.0f, ImGui::GetStyle().ItemSpacing.y));
    ImGui::BeginGroup(); // one item, for tooltips
    for (int i = 0; i < numOptions; ++i)
    {
        if (i > 0)
            ImGui::SameLine();
        const bool isSelected = i == selected;
        const ScopedId optionId (i);
        if (isSelected)
            ImGui::PushStyleColor (ImGuiCol_Button, ImGui::GetStyleColorVec4 (ImGuiCol_ButtonActive));
        if (ImGui::Button (options[i]) && ! isSelected)
        {
            selected = i;
            changed = true;
        }
        if (isSelected)
            ImGui::PopStyleColor();
    }
    ImGui::EndGroup();
    return changed;
}

bool valueContextMenu (const char* menuId, float& value, float minValue, float maxValue, float defaultValue, const char* format)
{
    if (ImGui::IsItemClicked (ImGuiMouseButton_Right))
        ImGuiJuceInput::requestClipboardRefreshForCurrentContext(); // so "Paste" sees the current clipboard

    if (! ImGui::BeginPopupContextItem (menuId))
        return false;

    bool changed = false;
    if (ImGui::MenuItem ("Copy"))
    {
        char text[32];
        std::snprintf (text, sizeof (text), format, static_cast<double> (value));
        const char* start = text;
        while (*start == ' ')
            ++start;
        ImGui::SetClipboardText (start);
    }

    const char* clip = ImGui::GetClipboardText();
    char* end = nullptr;
    const float pasted = clip != nullptr ? std::strtof (clip, &end) : 0.0f;
    const bool canPaste = clip != nullptr && end != clip && std::isfinite (pasted);
    if (ImGui::MenuItem ("Paste", nullptr, false, canPaste))
    {
        value = std::clamp (pasted, minValue, maxValue);
        changed = true;
    }

    ImGui::Separator();
    if (ImGui::MenuItem ("Reset to Default"))
    {
        value = defaultValue;
        changed = true;
    }
    ImGui::EndPopup();
    return changed;
}

//==============================================================================
SettingsForm::SettingsForm (const char* id, float controlWidthInFontSizes)
    : key (ImGui::GetID (id)),
      column (ImGui::GetStateStorage()->GetFloat (key, 0.0f)),
      width (ImGui::GetFontSize() * controlWidthInFontSizes)
{
}

SettingsForm::~SettingsForm()
{
    if (widest > column)
        ImGui::GetStateStorage()->SetFloat (key, widest);
}

void SettingsForm::title (const char* text)
{
    widest = std::max (widest, ImGui::CalcTextSize (text, nullptr, true).x);
    const float x = std::max (column, widest) + 2.0f * ImGui::GetStyle().ItemSpacing.x;

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted (text, ImGui::FindRenderedTextEnd (text));
    ImGui::SameLine (ImGui::GetCursorStartPos().x + x);
}

bool SettingsForm::slider (const char* text, float& value, float minValue, float maxValue, const char* format, ImGuiSliderFlags flags)
{
    const ScopedId id (text);
    title (text);
    ImGui::SetNextItemWidth (width);
    return ImGui::SliderFloat ("##value", &value, minValue, maxValue, format,
                               flags | ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat);
}

bool SettingsForm::sliderInt (const char* text, int& value, int minValue, int maxValue, const char* format, ImGuiSliderFlags flags)
{
    const ScopedId id (text);
    title (text);
    ImGui::SetNextItemWidth (width);
    return ImGui::SliderInt ("##value", &value, minValue, maxValue, format, flags | ImGuiSliderFlags_AlwaysClamp);
}

bool SettingsForm::choice (const char* text, int& selected, const char* const* options, int numOptions)
{
    title (text);
    return buttonSelector (text, selected, options, numOptions);
}
} // namespace asx::fw::ui
