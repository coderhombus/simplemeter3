#include "ChannelStripUi.h"

#include "third_party/imgui/imgui.h"

namespace asx::features
{
using Kind = fw::ui::ParameterGroup::Kind;

ChannelStripUi::MainTab::MainTab()
    : input ("Input", { { "inputGain", Kind::knob } }),
      output ("Output", { { "outputGain", Kind::knob } }),
      bypass ("Bypass", { { "pluginBypass", Kind::toggle } }, 8.0f)
{
    row.add (input);
    row.add (output);
    row.add (bypass);
}

void ChannelStripUi::MainTab::draw (fw::ui::PanelContext& context)
{
    row.draw (context.parameters, ImGui::GetContentRegionAvail());
}

void ChannelStripUi::addTabsTo (fw::ui::TabbedPanel& panel)
{
    panel.add (mainTab);
}
} // namespace asx::features
