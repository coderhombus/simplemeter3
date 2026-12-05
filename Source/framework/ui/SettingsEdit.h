#pragma once

#include <utility>

namespace asx::fw::ui
{
/**
    One frame's editable copy of a settings struct. Panels change `value` and report changes
    with `changed |= ImGui::Checkbox (...)`; the editor commits the copy once at the end of the
    frame if anything changed. Keeps draw code free of locks and of (settings, bool&) pairs.

    Threads and lifetime: render thread; a local of one frame (copied out of a StateStore at
    the start, committed back at the end).
*/
template <typename Settings>
struct SettingsEdit
{
    explicit SettingsEdit (Settings initial) : value (std::move (initial)) {}

    Settings value;
    bool changed = false;

    /** Records a widget's result: `edit.track (ImGui::Checkbox ("A", &edit.value.a));` */
    bool track (bool widgetChanged) noexcept
    {
        changed |= widgetChanged;
        return widgetChanged;
    }
};
} // namespace asx::fw::ui
