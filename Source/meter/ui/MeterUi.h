#pragma once

#include "framework/ui/EditorMenu.h"
#include "framework/ui/SettingsEdit.h"
#include "meter/MeterSettings.h"
#include "meter/ui/MeterAction.h"
#include "meter/ui/MeterSettingsDialog.h"
#include "meter/ui/MeterView.h"

#include <array>
#include <cstdint>
#include <span>

struct ImVec2;

namespace asx::meter
{
class MeterSection;

/**
    The editor side of the metering feature: both meter views, the settings dialog and the
    meter's menu items. Every request (click on a meter, its right-click menu, a menu item, a
    dialog button) goes through apply(), which acts on both meters.

    Owned by the editor; constructed and destroyed on the message thread before rendering
    starts / after it stops; everything else runs in the render callback. Holds a reference to
    the MeterSection, which the processor owns and which outlives the editor.
*/
class MeterUi
{
public:
    explicit MeterUi (MeterSection& meters);

    /** One meter in a bordered child window of the given size at the cursor. */
    void drawMeter (int index, const ImVec2& size, const MeterSettings& settings);

    /** The settings dialog, if open (draw at window level, not inside a menu). */
    void drawDialogs (fw::ui::SettingsEdit<MeterSettings>& edit);

    /** "Meters...", "Reset Holds", "Reset Loudness", for the app's Settings menu. */
    void drawMenuItems();

    /** Rows for the Help > Mouse & Keyboard table. */
    static std::span<const fw::ui::ShortcutRow> shortcutRows() noexcept;

    /** Applies a request to both meters. */
    void apply (MeterAction action);

    /** Clears holds, max readouts and bar fall-back on both meters. */
    void resetHolds();

private:
    void syncLayout();

    MeterSection& meters;
    std::array<MeterView, 2> views { MeterView { "Input", false }, MeterView { "Output", true } };
    MeterSettingsDialog dialog;
    std::uint32_t seenLayoutGeneration = ~0u;
};
} // namespace asx::meter
