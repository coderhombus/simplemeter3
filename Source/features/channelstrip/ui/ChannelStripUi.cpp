#include "ChannelStripUi.h"

#include "features/channelstrip/ChannelStripParameters.h"
#include "third_party/imgui/imgui.h"

namespace asx::features
{
using Kind = fw::ui::ParameterGroup::Kind;

ChannelStripUi::MainTab::MainTab()
    : input ("Input", { { channelStripParameters::inputGain, Kind::knob } }),
      output ("Output", { { channelStripParameters::outputGain, Kind::knob } }),
      bypass ("Bypass", { { channelStripParameters::pluginBypass, Kind::toggle } }, 8.0f)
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
