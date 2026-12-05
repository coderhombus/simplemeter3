# Vendored UI libraries

Copied into the repository (not submodules) and compiled as `third_party_sources`
in `xmake.lua`, without the project's warning flags. Keep local changes to a minimum
and list every one here, so the libraries can be updated.

| Library | Version | Upstream | Files |
| --- | --- | --- | --- |
| Dear ImGui (docking branch) | 1.92.5 WIP | https://github.com/ocornut/imgui | `imgui/imgui*.{h,cpp}`, `imgui/imstb_*.h`, `imgui/imgui_impl_opengl3*` |
| ImPlot | 0.17 WIP | https://github.com/epezent/implot | `implot/` |
| imgui-knobs | — | https://github.com/altschuler/imgui-knobs | `imgui-knobs/` (not used yet) |

## Configuration

- `imgui/imconfig.h` is the stock file and is **not used**: xmake defines
  `IMGUI_USER_CONFIG="framework/imgui/ImGuiUserConfig.h"`, which makes ImGui's current-context
  pointer `thread_local` (see that file for why).
- `IMGUI_DISABLE_DEMO_WINDOWS` is defined in release builds (`imgui_demo.cpp` compiles to stubs).

## Local modifications

- `implot/implot.cpp`, `implot/implot_internal.h`: `GImPlot` declared `thread_local`
  (present since the initial commit; same reason as the ImGui context).
- `implot/`, `imgui-knobs/`: `#include "../imgui/imgui.h"` (and `imgui_internal.h`) instead of
  `"imgui.h"`, so the three libraries need no extra include paths.

## Not used any more

- The JUCE platform backend `imgui_impl_juce.*` (Nature Is Frequency, JUCE-imgui) was replaced
  by `Source/framework/imgui/ImGuiJuceInput.*`, which queues input on the message thread and applies it on the
  OpenGL thread (audit findings C2, H4, H5).
