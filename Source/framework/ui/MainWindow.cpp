#include "MainWindow.h"

#include "third_party/imgui/imgui_internal.h" // ImGuiDockNodeFlags_NoTabBar

namespace asx::fw::ui
{
MainWindow::MainWindow (const char* title, bool showTabBar, const ImVec2& minSize)
{
    ImGuiDockNodeFlags dockFlags = ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoUndocking;
    dockFlags |= showTabBar ? static_cast<ImGuiDockNodeFlags> (ImGuiDockNodeFlags_AutoHideTabBar)
                            : static_cast<ImGuiDockNodeFlags> (ImGuiDockNodeFlags_NoTabBar);

    const ImGuiID dock = ImGui::DockSpaceOverViewport (0, nullptr, dockFlags);
    ImGui::SetNextWindowDockID (dock, ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar (ImGuiStyleVar_WindowMinSize, minSize);
    visible = ImGui::Begin (title, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_MenuBar);
}

MainWindow::~MainWindow()
{
    ImGui::End(); // always paired with Begin
    ImGui::PopStyleVar();
}
} // namespace asx::fw::ui
