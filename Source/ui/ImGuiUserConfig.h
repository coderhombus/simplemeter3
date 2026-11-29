#pragma once

// Dear ImGui build configuration, selected with IMGUI_USER_CONFIG in xmake.lua
// (it replaces the stock imgui/core/imconfig.h for every file that includes imgui.h).

// Each thread gets its own "current context". JUCE (>= 7.0.3) renders every plugin
// instance's OpenGL context on one shared thread, and editors are created on the message
// thread, so a process-wide GImGui would be switched under another thread's feet.
// Defined in ui/ImGuiJuceInput.cpp. ImPlot's GImPlot is thread_local in the vendored copy.
struct ImGuiContext;
extern thread_local ImGuiContext* SM3ImGuiTLS;
#define GImGui SM3ImGuiTLS

// Release builds don't need the demo/style-editor windows.
#ifdef NDEBUG
 #define IMGUI_DISABLE_DEMO_WINDOWS
#endif
