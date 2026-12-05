#pragma once

#include "framework/ui/SettingsEdit.h"
#include "meter/MeterSettings.h"
#include "meter/ui/MeterAction.h"

namespace asx::fw::ui { class SettingsForm; }

namespace asx::meter
{
class MeterSection;

/**
    The "Meter Settings" dialog: a non-modal popup with one tab per SettingsGroup, a per-tab
    "Reset to Defaults" and a "Reset All". A click outside closes it, like a menu.

    Owned by MeterUi; render thread only. open() may be called from a menu: the popup itself is
    opened and drawn by draw(), at window level, because a popup drawn inside a menu would close
    with the menu.
*/
class MeterSettingsDialog
{
public:
    void open() noexcept { openRequested = true; }

    /** Draws the dialog if it is open. Edits go into `edit`; returns a request for a button
        that acts on the meters (Reset Loudness Now). */
    MeterAction draw (fw::ui::SettingsEdit<MeterSettings>& edit, const MeterSection& meters);

private:
    using Edit = fw::ui::SettingsEdit<MeterSettings>;

    using Form = fw::ui::SettingsForm;

    void drawDisplayTab (Edit&, Form&);
    void drawHoldsTab (Edit&, Form&);
    void drawMeasurementTab (Edit&, Form&, const MeterSection&);
    MeterAction drawPlaybackTab (Edit&);
    void drawReadoutsTab (Edit&, Form&);
    void drawScaleTab (Edit&, Form&);

    bool openRequested = false;
};
} // namespace asx::meter
