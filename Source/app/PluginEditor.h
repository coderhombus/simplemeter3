#pragma once

#include "framework/editor/ImGuiEditorHost.h"
#include "framework/ui/ControlPanel.h"
#include "framework/ui/ParameterControls.h"
#include "meter/ui/MeterUi.h"

struct ImVec2;

namespace asx::app
{
class PluginProcessor;

/**
    This plugin's window: a menu bar, the input and output meters either side of a centre
    panel, and a bottom panel. drawFrame() only lays out and orchestrates; the meter UI lives
    in meter::MeterUi, the menu in MainMenuBar, and the ImGui/OpenGL hosting in
    fw::ImGuiEditorHost (see there for threads and lifetimes).

    Settings are edited on a per-frame copy (fw::ui::SettingsEdit) and written back to the
    processor once per frame, only if something changed.
*/
class PluginEditor final : public fw::ImGuiEditorHost
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;

private:
    void drawFrame() override;
    void editorResized (int width, int height) override;
    void layoutChanged (const juce::String& iniText) override;

    void drawCentrePanel (const ImVec2& size);
    void drawBottomPanel (const ImVec2& size);

    PluginProcessor& processor;
    meter::MeterUi meterUi;
    fw::ui::ParameterControls parameterControls;

    // Bottom panel: one group per feature, left to right.
    fw::ui::ParameterGroup inputGroup { "Input", { { "inputGain", fw::ui::ParameterGroup::Kind::knob } } };
    fw::ui::ParameterGroup outputGroup { "Output", { { "outputGain", fw::ui::ParameterGroup::Kind::knob } } };
    fw::ui::ParameterGroup bypassGroup { "Bypass", { { "pluginBypass", fw::ui::ParameterGroup::Kind::toggle } }, 8.0f };
    fw::ui::ControlPanel bottomPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
} // namespace asx::app
