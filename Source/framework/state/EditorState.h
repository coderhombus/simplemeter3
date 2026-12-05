#pragma once

#include "framework/state/KeyValues.h"

#include <algorithm>
#include <string>

namespace asx::fw::state
{
/**
    Per-instance editor state, saved with the plugin state but never automatable: window size,
    the dock layout and the editor preferences in the menu. Plain C++ (unit-tested without JUCE).

    Written by the editor (size: message thread; layout and preferences: render thread) through
    the processor's StateStore<EditorState>.
*/
struct EditorState
{
    static constexpr int kMinWidth = 400, kMinHeight = 300, kMaxSize = 4096;

    int width = 768;
    int height = 512;
    bool showTabBar = true;          ///< dock tab bar behind a small triangle (false: none)
    bool allowKeyboardInput = true;  ///< window may take keyboard focus for typing values
    std::string layout;              ///< Dear ImGui ini text (dock layout); stored as text, not a key/value
    std::string bottomTab;           ///< id() of the bottom panel's selected tab; stored as text

    EditorState sanitised() const
    {
        EditorState s = *this;
        s.width = std::clamp (s.width, kMinWidth, kMaxSize);
        s.height = std::clamp (s.height, kMinHeight, kMaxSize);
        return s;
    }

    KeyValues toKeyValues() const
    {
        return {
            { "width",              width },
            { "height",             height },
            { "showTabBar",         showTabBar ? 1.0 : 0.0 },
            { "allowKeyboardInput", allowKeyboardInput ? 1.0 : 0.0 },
        };
    }

    /** Missing values keep their defaults; the result is sanitised. The text fields (layout,
        bottomTab) are not included. */
    static EditorState fromKeyValues (const KeyLookup& lookup)
    {
        EditorState s;
        const KeyReader r (lookup);
        r.read ("width", s.width);
        r.read ("height", s.height);
        r.read ("showTabBar", s.showTabBar);
        r.read ("allowKeyboardInput", s.allowKeyboardInput);
        return s.sanitised();
    }

    bool operator== (const EditorState&) const = default;
};
} // namespace asx::fw::state
