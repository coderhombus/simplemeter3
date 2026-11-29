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

Useful options (`xmake f --help` lists them all):

```sh
xmake f --copy_plugins=y   # also copy plugins to ~/Library/Audio/Plug-Ins (macOS) / ~/.vst3 (Linux)
xmake f --universal=y      # macOS: arm64 + x86_64 universal binaries
```

`xmake f` options are reset whenever you change mode with `xmake f -m …`, so pass
them again together with the mode (`xmake f -m release --copy_plugins=y`).

## Editors

Every build writes `build/compile_commands.json`, so clangd-based editors
get full code completion and navigation once you've built once.

**VS Code**: open the folder and install the recommended extensions (clangd,
CodeLLDB, xmake). `Cmd/Ctrl+Shift+B` builds, and the Run & Debug panel has
*Debug Standalone* and *Debug VST3 in host* (it asks for your DAW's path).

**Zed / Gram**: open the folder. clangd picks up the compile database by itself.
Build and run with `task: spawn` (tasks in `.zed/tasks.json` / `.gram/tasks.json`).
Zed's debugger has *Debug Standalone* configurations in `.zed/debug.json`.
In Gram, use the *debug Standalone in terminal* task.

**Xcode**: run `xmake xcode` and open `build/xcode/simplemeter3.xcodeproj`.
Cmd-B builds through xmake (the Debug/Release configurations map to xmake modes),
and Cmd-R runs the Standalone app under the Xcode debugger. To debug in a DAW,
change the scheme's executable (Product › Scheme › Edit Scheme › Run). Re-run `xmake xcode`
if you move the project. Xcode doesn't index external-build projects, so
code completion there is limited; the editors above do have it.

## How the build is organised

```
xmake.lua                   project settings: name, codes, formats, modules, sources
xmake/juce.lua              reusable JUCE support (options, juce_plugin(), `xmake xcode`)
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
