#pragma once

#include "framework/ui/SettingsEdit.h"
#include "framework/state/EditorState.h"

namespace asx::meter { class MeterUi; }

namespace asx::app
{
/** The main window's menu bar: Settings (meter items, then editor preferences) and Help.
    The app decides the order; the items come from meter::MeterUi and fw::ui. Render thread. */
void drawMainMenuBar (fw::ui::SettingsEdit<fw::state::EditorState>& editor, meter::MeterUi& meterUi);
} // namespace asx::app
