#pragma once

#include "third_party/imgui/imgui.h"

/**
    RAII guards for Dear ImGui's Begin/End and Push/Pop pairs, so an early return or a
    forgotten End can't unbalance the stacks. Header-only: each is two calls.

        if (const fw::ui::Child child { "meter", size, ImGuiChildFlags_Borders })
            view.draw (...);           // EndChild() runs whatever BeginChild() returned

        if (const fw::ui::Popup popup { "##menu" })
            ImGui::MenuItem ("Reset");  // EndPopup() runs only if the popup is open

    Threads: the render thread (the thread of the current ImGui context); locals of one frame.
*/
namespace asx::fw::ui
{
class ScopedId
{
public:
    explicit ScopedId (const char* id) { ImGui::PushID (id); }
    explicit ScopedId (const void* id) { ImGui::PushID (id); }
    explicit ScopedId (int id)         { ImGui::PushID (id); }
    ~ScopedId()                        { ImGui::PopID(); }
    ScopedId (const ScopedId&) = delete;
    ScopedId& operator= (const ScopedId&) = delete;
};

class ScopedStyleVar
{
public:
    ScopedStyleVar (ImGuiStyleVar var, float value)         { ImGui::PushStyleVar (var, value); }
    ScopedStyleVar (ImGuiStyleVar var, const ImVec2& value) { ImGui::PushStyleVar (var, value); }
    ~ScopedStyleVar()                                       { ImGui::PopStyleVar(); }
    ScopedStyleVar (const ScopedStyleVar&) = delete;
    ScopedStyleVar& operator= (const ScopedStyleVar&) = delete;
};

class ScopedStyleColour
{
public:
    ScopedStyleColour (ImGuiCol colour, const ImVec4& value) { ImGui::PushStyleColor (colour, value); }
    ~ScopedStyleColour()                                     { ImGui::PopStyleColor(); }
    ScopedStyleColour (const ScopedStyleColour&) = delete;
    ScopedStyleColour& operator= (const ScopedStyleColour&) = delete;
};

/** Current font at another size (logical pixels). */
class ScopedFontSize
{
public:
    explicit ScopedFontSize (float size) { ImGui::PushFont (nullptr, size); }
    ~ScopedFontSize()                    { ImGui::PopFont(); }
    ScopedFontSize (const ScopedFontSize&) = delete;
    ScopedFontSize& operator= (const ScopedFontSize&) = delete;
};

/** BeginChild / EndChild. EndChild() must run whatever BeginChild() returned. */
class Child
{
public:
    Child (const char* id, const ImVec2& size, ImGuiChildFlags childFlags = 0, ImGuiWindowFlags windowFlags = 0)
        : visible (ImGui::BeginChild (id, size, childFlags, windowFlags)) {}
    ~Child() { ImGui::EndChild(); }
    explicit operator bool() const noexcept { return visible; }
    Child (const Child&) = delete;
    Child& operator= (const Child&) = delete;

private:
    bool visible;
};

/** BeginPopup / EndPopup. EndPopup() runs only when the popup is open. */
class Popup
{
public:
    explicit Popup (const char* id, ImGuiWindowFlags flags = 0) : open (ImGui::BeginPopup (id, flags)) {}
    ~Popup() { if (open) ImGui::EndPopup(); }
    explicit operator bool() const noexcept { return open; }
    Popup (const Popup&) = delete;
    Popup& operator= (const Popup&) = delete;

private:
    bool open;
};

/** BeginMenu / EndMenu. */
class Menu
{
public:
    explicit Menu (const char* label, bool enabled = true) : open (ImGui::BeginMenu (label, enabled)) {}
    ~Menu() { if (open) ImGui::EndMenu(); }
    explicit operator bool() const noexcept { return open; }
    Menu (const Menu&) = delete;
    Menu& operator= (const Menu&) = delete;

private:
    bool open;
};
} // namespace asx::fw::ui
