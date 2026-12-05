#pragma once

#include "third_party/imgui/imgui.h"

namespace asx::fw::ui
{
/**
    The editor's one main window, docked over the whole viewport, with a menu bar. RAII: Begin
    in the constructor, End in the destructor; draw inside only when it converts to true.

        if (const fw::ui::MainWindow window { identity::mainWindowTitle(), showTabBar, minSize })
            ...

    title: give it a stable "###id" so the saved dock layout doesn't depend on the visible name.
    showTabBar: the dock's tab bar appears behind a small triangle (auto-hide); false removes it.

    Threads and lifetime: render thread; a local of the frame function.
*/
class MainWindow
{
public:
    MainWindow (const char* title, bool showTabBar, const ImVec2& minSize);
    ~MainWindow();

    explicit operator bool() const noexcept { return visible; }

    MainWindow (const MainWindow&) = delete;
    MainWindow& operator= (const MainWindow&) = delete;

private:
    bool visible = false;
};
} // namespace asx::fw::ui
