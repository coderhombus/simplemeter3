#pragma once

#include <string>
#include <vector>

struct ImVec2;

namespace asx::fw::ui
{
class ParameterControls;

/** What a tab gets to draw with. A struct, so it can grow without changing every tab. */
struct PanelContext
{
    ParameterControls& parameters;
};

/**
    One tab of a TabbedPanel: a name and its content. Render thread only.

    label() is what the user sees; id() is a stable, never-shown name used for ImGui's ID and
    for remembering the selected tab, so a tab can be renamed without losing either. draw()
    is only called while the tab is selected, inside the tab's own scrolling content area and
    under PushID (id()).
*/
class PanelTab
{
public:
    virtual ~PanelTab() = default;

    virtual const char* label() const = 0;
    virtual const char* id() const = 0;
    virtual void draw (PanelContext& context) = 0;
};

/**
    A panel with a row of tabs; only the selected tab's content is drawn.

    The selected tab is kept in `selectedId` (e.g. a field of the editor state), read on the
    first frame to restore the selection, and updated when the user picks another tab, so it
    survives closing the editor. Tabs are referenced, not owned: keep them alive as long as the
    panel. add() before the first draw().

    Threads: add() while building the editor (message thread, before rendering starts); draw()
    on the render thread. Owned by the editor (a member).
*/
class TabbedPanel
{
public:
    void add (PanelTab& tab);

    /** Draws the panel at the cursor. Returns true if the selection changed (so the caller can
        save `selectedId`). */
    bool draw (PanelContext& context, const ImVec2& size, std::string& selectedId);

private:
    struct Entry
    {
        PanelTab* tab;
        std::string imguiLabel; // "label###id", made once
    };

    std::vector<Entry> tabs;
    bool selectionRestored = false;
};
} // namespace asx::fw::ui
