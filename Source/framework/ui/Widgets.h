#pragma once

#include "third_party/imgui/imgui.h"

/**
    Small immediate-mode widgets shared by every panel and dialog. Stateless: anything that
    must persist between frames lives in ImGui's own state storage, keyed by the widget's ID.
    Render thread only (inside ImGuiEditorHost::drawFrame()).
*/
namespace asx::fw::ui
{
/** Tooltip for the last item. Line breaks are written into the text (no automatic wrapping),
    so each tooltip keeps the shape it was written with. */
void itemTooltip (const char* text, ImGuiHoveredFlags delay = ImGuiHoveredFlags_DelayShort);

/** Checkbox with an optional tooltip; returns true when toggled. */
bool checkbox (const char* label, bool& value, const char* tooltip = nullptr);

/** A row of buttons acting as one selector (like radio buttons, but horizontal and compact).
    Returns true when the selection changed. One item, so a tooltip after it covers the row. */
bool buttonSelector (const char* id, int& selected, const char* const* options, int numOptions);

/** Right-click menu for the last item (a slider): Copy / Paste / Reset to Default. Mouse only,
    so it works even when the host keeps Cmd/Ctrl+C/V for itself. Call directly after the
    item (it attaches to the last item). Returns true when the value changed. */
bool valueContextMenu (const char* menuId, float& value, float minValue, float maxValue, float defaultValue, const char* format);

/**
    A settings form: rows of "title  control", with every control starting in one column after
    the widest title of the form, so sliders and button rows line up, also across tabs.

    The column width is learned from the titles drawn (kept in ImGui's state storage under the
    form's ID and only ever grows), so no list of titles is needed. A title wider than all
    earlier ones moves the column once, on the first frame it is drawn.

        fw::ui::SettingsForm form ("meterSettings");
        changed |= form.slider ("Window", value, 1.0f, 5000.0f, "%.1f ms", ImGuiSliderFlags_Logarithmic);
        changed |= form.choice ("Mode", mode, kModes, 2);

    Threads and lifetime: render thread; a local where the form is drawn (its state lives in
    ImGui's storage, so nothing needs to be kept between frames).
*/
class SettingsForm
{
public:
    explicit SettingsForm (const char* id, float controlWidthInFontSizes = 14.0f);
    ~SettingsForm();

    /** Draws the title and moves to the controls' column; the next item is the control. */
    void title (const char* title);

    /** Width for slider-like controls. */
    float controlWidth() const noexcept { return width; }

    bool slider (const char* title, float& value, float minValue, float maxValue, const char* format, ImGuiSliderFlags flags = 0);
    bool sliderInt (const char* title, int& value, int minValue, int maxValue, const char* format, ImGuiSliderFlags flags = 0);
    bool choice (const char* title, int& selected, const char* const* options, int numOptions);

    SettingsForm (const SettingsForm&) = delete;
    SettingsForm& operator= (const SettingsForm&) = delete;

private:
    ImGuiID key;
    float column;
    float widest = 0.0f;
    float width;
};
} // namespace asx::fw::ui
