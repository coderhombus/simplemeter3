#pragma once

#include <span>

/**
    Menu items every plugin built on ImGuiEditorHost shares. The app decides where they go in
    its menu bar. Render thread only.
*/
namespace asx::fw::ui
{
/** Editor preferences as menu checkboxes. Returns true when one changed. */
bool drawEditorPreferenceItems (bool& showTabBar, bool& allowKeyboardInput);

struct ShortcutRow
{
    const char* action;
    const char* effect;
};


/** "Mouse & Keyboard" submenu: the plugin's own rows first, then the generic ones (typing
    values, copy / paste, the value context menu), and a note on hosts that keep shortcuts. */
void drawMouseAndKeyboardHelp (std::span<const ShortcutRow> pluginRows);

/** Plugin name and version, greyed out (the last line of a Help menu). */
void drawVersionLine();
} // namespace asx::fw::ui
