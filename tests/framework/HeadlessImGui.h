#pragma once

// Dear ImGui + ImPlot without a window or GPU, for testing UI code: frames are built (draw
// data included) but never rendered, and mouse input is injected through ImGuiIO. The
// contexts are current on the constructing thread for the object's lifetime.

#include "third_party/imgui/imgui.h"
#include "third_party/implot/implot.h"

#include <utility>

namespace asx::test
{
class HeadlessImGui
{
public:
    explicit HeadlessImGui (ImVec2 displaySize = ImVec2 (400.0f, 500.0f))
    {
        imgui = ImGui::CreateContext();
        ImGui::SetCurrentContext (imgui);
        implot = ImPlot::CreateContext();
        ImPlot::SetCurrentContext (implot);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = displaySize;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // atlas built on demand, never uploaded
        io.Fonts->AddFontDefault();
    }

    ~HeadlessImGui()
    {
        ImPlot::DestroyContext (implot);
        ImGui::DestroyContext (imgui);
    }

    HeadlessImGui (const HeadlessImGui&) = delete;
    HeadlessImGui& operator= (const HeadlessImGui&) = delete;

    /** One frame of dt seconds; fn draws inside a full-screen host window. */
    template <typename Fn>
    void frame (float dt, Fn&& fn)
    {
        ImGui::GetIO().DeltaTime = dt;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos (ImVec2 (0, 0));
        ImGui::SetNextWindowSize (ImGui::GetIO().DisplaySize);
        ImGui::Begin ("host", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        fn();
        ImGui::End();
        ImGui::Render();
    }

    /** Moves the mouse to pos, then presses and releases a button, one frame each. */
    template <typename Fn>
    void click (ImVec2 pos, ImGuiMouseButton button, Fn&& draw, float dt = 0.016f)
    {
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent (pos.x, pos.y);
        frame (dt, draw);
        io.AddMouseButtonEvent (button, true);
        frame (dt, draw);
        io.AddMouseButtonEvent (button, false);
        frame (dt, draw);
    }

private:
    ImGuiContext* imgui = nullptr;
    ImPlotContext* implot = nullptr;
};
} // namespace asx::test
