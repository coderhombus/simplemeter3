// Framework widgets, driven headlessly (see HeadlessImGui.h).

#include "framework/TestHarness.h"
#include "framework/HeadlessImGui.h"

#include "framework/ui/Scoped.h"
#include "framework/ui/SettingsEdit.h"
#include "framework/ui/Widgets.h"
#include "third_party/imgui/imgui_internal.h"

namespace
{
using asx::test::HeadlessImGui;
namespace ui = asx::fw::ui;
} // namespace

TEST_CASE ("Widgets: SettingsForm starts every control in one column, which only grows")
{
    HeadlessImGui gui;
    float a = 1.0f, b = 2.0f, c = 3.0f;
    float xA = 0, xB = 0, xC = 0;
    bool wide = false;

    auto draw = [&]
    {
        ui::SettingsForm form ("form");
        form.slider ("A", a, 0.0f, 10.0f, "%.1f");
        xA = ImGui::GetItemRectMin().x;
        form.slider ("A longer title", b, 0.0f, 10.0f, "%.1f");
        xB = ImGui::GetItemRectMin().x;
        if (wide)
        {
            form.slider ("An even longer title than that", c, 0.0f, 10.0f, "%.1f");
            xC = ImGui::GetItemRectMin().x;
        }
    };

    gui.frame (0.016f, draw); // learns the widest title
    gui.frame (0.016f, draw);
    CHECK (xA == xB);
    CHECK (xA > ImGui::CalcTextSize ("A longer title").x);

    wide = true; // a wider title moves the column once...
    gui.frame (0.016f, draw);
    gui.frame (0.016f, draw);
    CHECK (xA == xC && xB == xC);
    const float widened = xA;

    wide = false; // ...and it stays there when that row goes away (no jumping between tabs)
    gui.frame (0.016f, draw);
    CHECK (xA == widened);
}

TEST_CASE ("Widgets: buttonSelector selects on click and reports a change once")
{
    HeadlessImGui gui;
    static constexpr const char* kOptions[] = { "One", "Two", "Three" };
    int selected = 0, changes = 0;
    ImVec2 second {};

    auto draw = [&]
    {
        if (ui::buttonSelector ("sel", selected, kOptions, 3))
            ++changes;
        // the group's rect covers all three buttons; the second one starts a third of the way in
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        second = ImVec2 (min.x + (max.x - min.x) * 0.5f, (min.y + max.y) * 0.5f);
    };

    gui.frame (0.016f, draw);
    gui.click (second, ImGuiMouseButton_Left, draw);
    CHECK (selected == 1);
    CHECK (changes == 1);

    gui.click (second, ImGuiMouseButton_Left, draw); // clicking the selected option changes nothing
    CHECK (selected == 1);
    CHECK (changes == 1);
}

TEST_CASE ("Widgets: value context menu resets to the default")
{
    HeadlessImGui gui;
    float value = 7.0f;
    bool changed = false;
    ImVec2 slider {};

    auto draw = [&]
    {
        ImGui::SliderFloat ("##v", &value, 0.0f, 10.0f);
        slider = ImVec2 (ImGui::GetItemRectMin().x + 10.0f, ImGui::GetItemRectMin().y + 5.0f);
        changed |= ui::valueContextMenu ("##menu", value, 0.0f, 10.0f, 2.5f, "%.1f");
    };

    gui.frame (0.016f, draw);
    gui.click (slider, ImGuiMouseButton_Right, draw);
    ImGuiContext& g = *ImGui::GetCurrentContext();
    REQUIRE (g.OpenPopupStack.Size == 1);
    ImGuiWindow* menu = g.OpenPopupStack[0].Window;
    REQUIRE (menu != nullptr);

    // Items: Copy, Paste, separator, Reset to Default.
    const ImGuiStyle& style = ImGui::GetStyle();
    const float item = ImGui::GetFontSize() + style.ItemSpacing.y;
    const float separator = style.ItemSpacing.y + 1.0f;
    gui.click (ImVec2 (menu->Pos.x + style.WindowPadding.x + 10.0f,
                       menu->Pos.y + style.WindowPadding.y + 2.0f * item + separator + item * 0.5f),
               ImGuiMouseButton_Left, draw);
    CHECK (changed);
    CHECK (value == 2.5f);
    CHECK (g.OpenPopupStack.Size == 0);
}

TEST_CASE ("Widgets: scoped guards keep the ID and style stacks balanced")
{
    HeadlessImGui gui;
    gui.frame (0.016f, [&] {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const int ids = window->IDStack.Size;
        const int styles = ImGui::GetCurrentContext()->StyleVarStack.Size;
        {
            const ui::ScopedId id ("x");
            const ui::ScopedStyleVar var (ImGuiStyleVar_Alpha, 0.5f);
            const ui::Popup closed ("##notOpen"); // not open: EndPopup must not run
            CHECK (! closed);
            {
                const ui::Child child ("child", ImVec2 (50, 50));
            }
        }
        CHECK (window->IDStack.Size == ids);
        CHECK (ImGui::GetCurrentContext()->StyleVarStack.Size == styles);
        CHECK (ImGui::GetCurrentWindow() == window);
    });
}

TEST_CASE ("Widgets: SettingsEdit records changes")
{
    struct S { bool a = false; };
    ui::SettingsEdit<S> edit { S {} };
    CHECK (! edit.track (false));
    CHECK (! edit.changed);
    CHECK (edit.track (true));
    CHECK (edit.changed);
    CHECK (! edit.track (false)); // a later unchanged widget doesn't clear it
    CHECK (edit.changed);
}
