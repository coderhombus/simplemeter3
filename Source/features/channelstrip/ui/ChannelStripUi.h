#pragma once

#include "framework/ui/ControlRow.h"
#include "framework/ui/TabbedPanel.h"

namespace asx::features
{
/**
    The channel strip's part of the editor: its tabs for the bottom panel. It knows the strip's
    parameter IDs and nothing of its processing.

    Owned by the editor (render thread only, after construction). addTabsTo() registers the
    tabs with a panel; this object must outlive the panel's use of them.
*/
class ChannelStripUi
{
public:
    void addTabsTo (fw::ui::TabbedPanel& panel);

private:
    /** "Channel Strip": input / output gain and Plugin Bypass. */
    class MainTab final : public fw::ui::PanelTab
    {
    public:
        MainTab();
        const char* label() const override { return "Channel Strip"; }
        const char* id() const override { return "channelStrip"; }
        void draw (fw::ui::PanelContext& context) override;

    private:
        fw::ui::ParameterGroup input, output, bypass;
        fw::ui::ControlRow row;
    };

    MainTab mainTab;
};
} // namespace asx::features
