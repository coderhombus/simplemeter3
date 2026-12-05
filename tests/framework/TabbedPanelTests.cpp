// fw::ui::TabbedPanel, driven headlessly.

#include "framework/TestHarness.h"
#include "framework/AllocationCounter.h"
#include "framework/HeadlessImGui.h"

#include <JuceHeader.h>

#include "framework/params/ParameterGestureQueue.h"
#include "framework/ui/ParameterControls.h"
#include "framework/ui/TabbedPanel.h"
#include "third_party/imgui/imgui_internal.h"

#include <string>

namespace
{
using asx::fw::ui::PanelContext;
using asx::fw::ui::PanelTab;
using asx::fw::ui::TabbedPanel;

struct CountingTab final : PanelTab
{
    CountingTab (const char* labelToUse, const char* idToUse) : labelText (labelToUse), idText (idToUse) {}
    const char* label() const override { return labelText; }
    const char* id() const override { return idText; }
    void draw (PanelContext&) override
    {
        ++draws;
        lastDrawnFrame = ImGui::GetFrameCount();
        ImGui::Button ("same name in every tab"); // IDs are scoped per tab
    }
    const char* labelText;
    const char* idText;
    int draws = 0, lastDrawnFrame = -1;
};

/** Minimal processor for ParameterControls (no parameters needed here). */
struct EmptyProcessor final : juce::AudioProcessor
{
    const juce::String getName() const override { return "Empty"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

struct Fixture
{
    EmptyProcessor processor;
    asx::fw::params::ParameterGestureQueue queue;
    asx::test::HeadlessImGui gui { ImVec2 (500.0f, 200.0f) };
    asx::fw::ui::ParameterControls controls { processor, queue };
    PanelContext context { controls };
    CountingTab a { "First", "first" }, b { "Second", "second" };
    TabbedPanel panel;
    std::string selected;
    int changes = 0;

    explicit Fixture (std::string saved = {}) : selected (std::move (saved))
    {
        panel.add (a);
        panel.add (b);
    }

    void frame()
    {
        gui.frame (0.016f, [&] {
            if (panel.draw (context, ImVec2 (400.0f, 150.0f), selected))
                ++changes;
        });
    }

    /** Centre of tab i in the (only) tab bar. */
    static ImVec2 tabCentre (int i)
    {
        ImGuiContext& g = *ImGui::GetCurrentContext();
        ImGuiTabBar* bar = g.TabBars.GetByIndex (0);
        const ImGuiTabItem& tab = bar->Tabs[i];
        return ImVec2 (bar->BarRect.Min.x + tab.Offset + tab.Width * 0.5f, (bar->BarRect.Min.y + bar->BarRect.Max.y) * 0.5f);
    }
};
} // namespace

TEST_CASE ("TabbedPanel: first tab by default, switching, only the selected tab drawn")
{
    Fixture f;
    f.frame();
    f.frame();
    CHECK (f.selected == "first");
    CHECK (f.changes == 1);
    CHECK (f.a.lastDrawnFrame == ImGui::GetFrameCount());
    CHECK (f.b.draws == 0);

    const auto second = Fixture::tabCentre (1);
    f.gui.click (second, ImGuiMouseButton_Left, [&] { if (f.panel.draw (f.context, ImVec2 (400.0f, 150.0f), f.selected)) ++f.changes; });
    f.frame();
    CHECK (f.selected == "second");
    CHECK (f.b.lastDrawnFrame == ImGui::GetFrameCount());
    CHECK (f.a.lastDrawnFrame < ImGui::GetFrameCount());
    CHECK (f.changes == 2);
}

TEST_CASE ("TabbedPanel: a saved selection is restored, an unknown one falls back")
{
    Fixture saved ("second");
    for (int i = 0; i < 4; ++i)
        saved.frame();
    CHECK (saved.selected == "second"); // not overwritten while ImGui catches up
    CHECK (saved.b.lastDrawnFrame == ImGui::GetFrameCount());
    CHECK (saved.changes == 0);

    Fixture removed ("aTabThatNoLongerExists");
    for (int i = 0; i < 3; ++i)
        removed.frame();
    CHECK (removed.selected == "first");
}

TEST_CASE ("TabbedPanel: drawing does not allocate once running")
{
    Fixture f;
    for (int i = 0; i < 5; ++i)
        f.frame();
    long allocations = 0;
    for (int i = 0; i < 50; ++i)
    {
        const asx::test::ScopedAllocationCount count;
        f.frame();
        allocations += count.count();
    }
    CHECK (allocations == 0);
}
