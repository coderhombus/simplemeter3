# simplemeter3

A JUCE audio plugin (VST3 + Standalone) with a Dear ImGui / ImPlot meter UI.

The project is built with [xmake](https://xmake.io). It doesn't use Projucer and
doesn't depend on any IDE: it builds from the terminal, VS Code, Zed, Gram or Xcode.

## Requirements

- **xmake** 2.9 or newer (`brew install xmake`, or see xmake.io)
- **JUCE** installed somewhere on your machine (the folder that contains `modules/`).
  JUCE isn't downloaded or copied into this repo.
- A C++20 compiler: Xcode command line tools on macOS, GCC/Clang on Linux, MSVC on Windows.
- Linux only, JUCE's system packages, e.g. on Debian/Ubuntu:
  `libasound2-dev libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxi-dev libxinerama-dev libxrandr-dev libxrender-dev libgl-dev libegl-dev`

## Telling the build where JUCE is

`xmake.lua` has `local JUCE_DIR = "/Applications/JUCE"`. To use a different
location, pick whichever suits you:

| How | Scope |
| --- | --- |
| Edit `JUCE_DIR` in `xmake.lua` | Everyone using the repo |
| `export JUCE_DIR=/path/to/JUCE` | Your shell / machine |
| `xmake f --juce_dir=/path/to/JUCE` | This checkout, until the next `xmake f -m …` |

If none of those exist, `~/JUCE`, `/Applications/JUCE`, `/opt/JUCE` and
`/usr/local/JUCE` are tried. The error message lists every path it looked at.

## Building

```sh
xmake                        # debug build (the default)
xmake f -m release && xmake  # release build
xmake run simplemeter3_Standalone
xmake clean
```

Build output goes into `build/artefacts/<mode>/`:

```
build/artefacts/debug/VST3/simplemeter3.vst3
build/artefacts/debug/Standalone/simplemeter3.app   (macOS; a plain executable on Linux)
```

After linking, the VST3 is also copied to `~/Library/Audio/Plug-Ins/VST3`
(macOS) or `~/.vst3` (Linux), as Projucer's Xcode exporter did. That way your DAW
always loads the latest build. Set `copy_plugins = false` in `xmake.lua` to turn
it off.

Useful options (`xmake f --help` lists them all):

```sh
xmake f --copy_plugins=n   # skip the copy step (overrides xmake.lua)
xmake f --universal=y      # macOS: arm64 + x86_64 universal binaries
```

`xmake f` options are reset whenever you run `xmake f` again (e.g. to change
mode), so pass them together with the mode (`xmake f -m release --universal=y`).

## Editors

Every build writes `build/compile_commands.json`, so clangd-based editors
get full code completion and navigation once you've built once.

**VS Code**: open the folder and install the recommended extensions (clangd,
CodeLLDB, xmake). `Cmd/Ctrl+Shift+B` builds, and the Run & Debug panel has the
debug configurations described under *Debugging*.

**Gram / Zed**: open the folder. These editors read the same `.vscode/tasks.json`
and `.vscode/launch.json`, and clangd finds the compile database by itself. Build
with `task: spawn` → *xmake: build*, and debug with `debugger: start`.

**Xcode**: run `xmake xcode` and open `build/xcode/simplemeter3.xcodeproj`.
Cmd-B builds through xmake (the Debug/Release configurations map to xmake modes),
and Cmd-R runs the Standalone app under the Xcode debugger (see *Debugging* below).
Re-run `xmake xcode` if you move the project. Xcode doesn't index external-build projects, so
code completion there is limited; the editors above do have it.

## Debugging

Debug builds (the default mode) define `DEBUG`/`_DEBUG`, so `JUCE_DEBUG` is on.
That means `DBG(...)` prints, `jassert` is active, and everything is built with
`-O0 -g`. Release builds remove both.

- **`DBG()` output** goes to stderr, which appears in the debugger console of VS Code,
  Gram/Zed and Xcode. Without a debugger, start the app or DAW from a terminal to see it,
  e.g. `/Applications/REAPER.app/Contents/MacOS/REAPER`. Apps launched from the Dock
  send it nowhere.
- **Console noise**: the debug configurations set `OS_ACTIVITY_MODE=disable`, which
  hides macOS system log messages (AppKit warnings, the DAW's own logging) that the
  debugger would otherwise show. `DBG()` isn't affected. Remove the `env` entry in
  `.vscode/launch.json` if you need those messages.
- **Breakpoints** work in your sources, headers and JUCE's own code. A failing
  `jassert` stops in the debugger at the assertion, like a breakpoint.
- **JUCE types**: `xmake/juce.lldbinit` makes `juce::String`, `Identifier`, `File`,
  `Array`/`OwnedArray` (size), `Atomic` and `CachedValue` show readable values. All three
  editors load it. In plain lldb: `command source xmake/juce.lldbinit`.

| Editor | Standalone | Plugin in a DAW |
| --- | --- | --- |
| VS Code | Run & Debug (F5) → *Debug Standalone* | *Debug VST3 in REAPER*, or *Attach to running host* |
| Gram / Zed | `debugger: start` → *Debug Standalone* | *Debug VST3 in REAPER* |
| Xcode | Cmd-R | Product › Scheme › Edit Scheme › Run › Executable → pick your DAW |
| Terminal | `xmake run -d simplemeter3_Standalone` | `lldb /Applications/REAPER.app/Contents/MacOS/REAPER` |

Debugging a plugin works best when the DAW itself is started by the debugger, so
`DBG()` output shows up too. Every debug session first runs `.vscode/prelaunch.sh`,
which builds and, for *Debug VST3 in REAPER*, quits a running REAPER first (REAPER
only runs one instance). It is called from the configurations' `initCommands`
rather than `preLaunchTask`, because Gram and Zed ignore `preLaunchTask`. For
another REAPER install or another DAW, change both the app path in `initCommands`
and `program` in `.vscode/launch.json`. Attaching to a running DAW gives you breakpoints only.
DAWs built with Apple's hardened runtime (Logic Pro, Ableton Live, …) don't allow
debuggers at all. Use REAPER, Bitwig, or JUCE's own AudioPluginHost
(`/Applications/JUCE/extras/AudioPluginHost`, build it once with Projucer or CMake).

## How the build is organised

```
xmake.lua                   project settings: name, codes, formats, modules, sources
xmake/juce.lua              reusable JUCE support (options, juce_plugin(), `xmake xcode`)
xmake/juce.lldbinit         debugger formatters for JUCE types
xmake/modules/juce/         helper scripts used by juce.lua
    modules.lua             reads JUCE module headers, resolves dependencies
    codegen.lua             generates JuceHeader.h and BinaryData.h/.cpp
    project.lua             sets up the SharedCode library and format wrappers
    bundle.lua              .vst3/.component/.app layout, Info.plist, signing
    xcode.lua               Xcode project generator
```

The targets follow the same structure as Projucer and JUCE's CMake support:
`simplemeter3_SharedCode` (your code + JUCE modules + BinaryData) is linked into
`simplemeter3_VST3` and `simplemeter3_Standalone`. The files Projucer used to
write into `JuceLibraryCode/` (`JuceHeader.h`, `BinaryData.*`) are generated
into `build/JuceLibraryCode/`, so `#include <JuceHeader.h>` and
`BinaryData::…` work as before.

## Using this for another JUCE project

Copy `xmake/` into the other project and write a small `xmake.lua`:

```lua
add_rules("mode.debug", "mode.release")
includes("xmake/juce.lua")

juce_plugin({
    name              = "MyPlugin",
    juce_dir          = "~/JUCE",
    company           = "MyCompany",
    manufacturer_code = "Mcmp",           -- 4 chars, first one upper-case
    plugin_code       = "Mplg",           -- 4 chars, unique per plugin
    formats           = {"VST3", "AU", "Standalone"},
    modules           = {"juce_audio_utils", "juce_dsp"},
    defines           = {"JUCE_VST3_CAN_REPLACE_VST2=0"},
    cxx_standard      = "c++20",
    sources           = {"Source/**.cpp"},
    headers           = {"Source/**.h"},
    resources         = {"Resources/*"},  -- optional BinaryData
})
```

To move a Projucer project over, copy the values from its `.jucer` file: plugin
name, company, plugin/manufacturer codes, formats, modules, and any
`JUCEOPTIONS` as `defines`. If the `.jucer` never set a plugin code, Projucer
generated one from the project ID: the first character upper-cased plus the next
three lower-cased (ID `GqC3NR` → `Gqc3`). Keep that value so DAWs still recognise
existing sessions. Other settings (`is_synth`, `needs_midi_input`, `bundle_id`,
`macos_min`, …) are listed with their defaults in `xmake/juce.lua`.

Supported formats are VST3, Standalone and AU (macOS). AAX, LV2 and AUv3 aren't
implemented.
