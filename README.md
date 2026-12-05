# SimpleMeter3

A JUCE audio plugin (VST3 + Standalone) with a Dear ImGui / ImPlot meter UI: peak or true
peak, RMS, and loudness (ITU-R BS.1770-5 / EBU R128: momentary, short-term, integrated,
loudness range) for 1 to 64 channels, with channel weighting from the host's layout.

The project is built with [xmake](https://xmake.io). It doesn't use Projucer and
doesn't depend on any IDE: it builds from the terminal, VS Code, Zed, Gram or Xcode.

## Requirements

- **xmake** 2.9 or newer (`brew install xmake`, or see xmake.io)
- **JUCE 8.0.9 or newer** installed somewhere on your machine (the folder that contains
  `modules/`). JUCE isn't downloaded or copied into this repo. Tested with 8.0.11 and 9.0.6.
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

Compiling JUCE takes a lot of memory per job. On machines with little RAM (8 GB or
less) limit the parallel jobs, e.g. `xmake -j2`.

Build output goes into `build/artefacts/<mode>/`:

```
build/artefacts/debug/VST3/SimpleMeter3.vst3
build/artefacts/debug/Standalone/SimpleMeter3.app   (macOS; a plain executable on Linux)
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

## Tests

```sh
xmake test                                    # unit tests (no JUCE needed, a few seconds)
xmake build simplemeter3_HostTests && xmake run simplemeter3_HostTests
```

- `simplemeter3_Tests` (`tests/meter/`, `tests/dsp/`, `tests/framework/state/`) covers the
  JUCE-independent code in `Source/dsp`, `Source/meter/dsp`, the meter settings and the
  editor state: RMS and peak measurement (exact and 1 ms histories), non-finite input,
  window changes, block-size independence, dB mapping, ticks, readouts, ballistics, holds and
  settings validation; K-weighting coefficients, EBU Tech 3341 (cases 1-5 at 44.1-192 kHz)
  and Tech 3342 (LRA cases 1-4), channel weights, true peak (BS.1770 Annex 2; SIMD path
  identical to the scalar one). It includes a
  stress test of the audio/UI thread interface; run it under ThreadSanitizer with
  `xmake f -m debug --policies=build.sanitizer.thread && xmake test`.
- `simplemeter3_HostTests` (`tests/app/`, `tests/features/`, `tests/meter/ui/`,
  `tests/framework/*Tests.cpp`) runs the real processor and editor, the channel strip, the
  framework (parameters, processing chain, tabs, widgets) and the meter UI headlessly: bus layouts
  (5.1, 7.1.4, ambisonic, 64 discrete; 65 refused), layout names and loudness weights,
  `processBlock` metering, reset on playback start (fake play head), no allocation in
  `processBlock` with every feature on, concurrent UI reads, state save/load (including
  corrupt and old states) and repeated editor open/close with two instances.
  `tests/meter/ui/MeterViewTests.cpp` drives the meter UI headlessly (ImGui + ImPlot without a window or
  GPU, mouse input injected): peak / true-peak source, loudness bar and its M/S/I label,
  readout rows, hold timing (frame-rate independent), playback resets, click and right-click
  menu, what hides when channels are narrow, and no allocation while drawing. Editor tests need a display. On a headless Linux
  machine use Xvfb: `Xvfb :99 & DISPLAY=:99 xmake run simplemeter3_HostTests`.
  `SIMPLEMETER3_VISUAL=1 xmake run simplemeter3_HostTests visual` opens an editor fed with a known
  signal (L: -6 dBFS peak / -9.01 dBFS RMS, R: -20 / -23.01) for a visual check.

`SIMPLEMETER3_VISUAL_LAYOUT=714` does the same on a 7.1.4 bus.
- `simplemeter3_Bench` (`tests/bench/`) prints the metering cost per feature in ns per sample
  and channel: `xmake f -m release && xmake build simplemeter3_Bench && xmake run simplemeter3_Bench`.
  Add `-DASX_TRUEPEAK_FORCE_SCALAR` to compare the true-peak SIMD path with the portable one.

Things only a DAW can verify (REAPER first) are listed in `tests/MANUAL.md`.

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

## Architecture

The plugin is a template: most of the code is meant to be reused by the next plugin, and
the parts that are SimpleMeter3's own are kept apart.

```
            app/          this plugin: processor, editor, menu, parameter list (composition only)
          /   |   \
  features/   |   meter/   features: channel strip (gain, Plugin Bypass), its UI tab
          \   |   /   \    meter: metering, settings, meter UI
           framework/   dsp/      framework: editor host, ImGui, parameters, state, processing chain
               |                  dsp: shared DSP building blocks (K-weighting, loudness window)
          third_party/            Dear ImGui, ImPlot, imgui-knobs
```

Dependencies point only downwards: `framework/` and `dsp/` know nothing about metering,
features or the app, and `features/` and `meter/` don't know each other. A new plugin keeps
`framework/`, `dsp/` and `features/`, and replaces `app/` and (usually) `meter/`. To check
the rule after a change:
`grep -rn '#include "\(app\|meter\|features\)/' Source/framework Source/dsp` prints nothing.

**Audio path** (`PluginProcessor::processBlock`):

```
input meter -> channel strip: input gain -> [core: this plugin's features] -> output gain -> Plugin Bypass -> output meter
```

Host Bypass (the host's own button) skips the strip: the input passes through, delayed by
the reported latency. See *Processing* below.

**Editor frame** (`PluginEditor::drawFrame`, render thread, once per display refresh):
copy the settings and editor state out of their stores; draw the main window (meters, the
bottom panel's selected tab, menus, the Meter Settings dialog); commit what changed back to
the stores once. Parameter edits don't touch the APVTS on the render thread: they are queued
(`fw::params::ParameterGestureQueue`) and handed to the host on the message thread, in order.

**Threads.** Every class says in its header comment which threads may call it and who owns
it. The overall split:

| Thread | Runs | Talks to the others through |
| --- | --- | --- |
| Message | construction, `prepareToPlay`, state save/load, host parameter changes, editor open/close and window events | `StateStore` (short lock), parameter gestures (from the render thread) |
| Audio | `processBlock`: meters and the channel strip. No locks, no allocation (tested) | atomics only: parameters (APVTS), meter outputs and requests in `MeterEngine` |
| Render (JUCE's OpenGL thread) | all ImGui / ImPlot drawing, user input handling | lock-free meter reads; `StateStore` copies; the gesture queue |

## How the code is organised

```
Source/
  app/                          this plugin (namespace asx::app)
    PluginIdentity.h            name, window title, state tag, env-var prefix (from xmake.lua)
    PluginProcessor.*           audio entry points, buses; owns the meters, the settings and
                                editor-state stores, and registers the saved-state sections
    PluginEditor.*              the window: lays out panels, commits settings once per frame
    MainMenuBar.*               menu order: meter items, editor preferences, Help
    Parameters.h                the plugin's automatable parameters, one list
  dsp/                          shared DSP building blocks, no JUCE (namespace asx::dsp)
    KWeighting.*                BS.1770 K-weighting filter: coefficients per rate, state per channel
    LoudnessWindow.*            sliding momentary / short-term loudness from ~10 ms ticks
    Lufs.h                      energy -> LUFS, "no value"
  features/                     reusable processing features (namespace asx::features)
    channelstrip/ChannelStrip.* the shared strip around an insert slot for the plugin's core:
                                input gain -> [core] -> output gain -> Plugin Bypass (pimpl)
    channelstrip/ChannelStripParameters.*  the strip's parameter IDs and specs
    channelstrip/ui/ChannelStripUi.*  the "Channel Strip" tab of the bottom panel
    gain/GainFeature.*          smoothed gain stage (input gain, output gain)
    bypass/BypassFeature.*      the plugin's own bypass: crossfade to the latency-aligned dry input
  framework/                    reusable plugin infrastructure (namespace asx::fw)
    editor/ImGuiEditorHost.*    AudioProcessorEditor hosting ImGui/ImPlot on juce::OpenGLContext:
                                contexts, fonts, frame pacing, resize fix, frame log, lifetimes
    processing/Feature.h        Feature interface, ProcessSpec, ProcessContext (audio + aligned dry)
    processing/FeatureChain.*   runs features in order; latency/alignment sums; dry signal;
                                chunking; host bypass. Is itself a Feature, so chains nest
    params/ParameterSpec.*      Float/Int/Bool/Choice specs -> JUCE parameters; LayoutBuilder
    params/Ranges.*             NormalisableRange factories: linear, skewed, logarithmic, custom
    params/Formats.*            value <-> text: plain, decibels, frequency, percent
    params/ParameterRef.h       typed lock-free reads for the audio thread (+ dB -> gain etc.)
    params/ParameterGestureQueue.*  UI edits -> message thread -> host, in order
    state/StateStore.h          thread-safe settings store (read-modify-write, sanitise, on-change)
    state/EditorState.h         window size, dock layout, editor preferences (no JUCE)
    state/KeyValues.h           key/value (de)serialisation helpers for settings structs (no JUCE)
    state/PluginStateSerializer.*  one versioned save/load: parameters + named sections
    imgui/ImGuiJuceInput.*      ImGui platform layer: JUCE input -> ImGui, thread-safe
    imgui/ImGuiUserConfig.h     Dear ImGui configuration (thread-local context)
    ui/Scoped.h                 RAII guards (IDs, styles, child windows, popups, menus)
    ui/Widgets.*                tooltip, checkbox, button selector, value context menu, SettingsForm
    ui/SettingsEdit.h           per-frame editable copy of a settings struct
    ui/MainWindow.*             docked main window with a menu bar
    ui/EditorMenu.*             shared menu items (editor preferences, Mouse & Keyboard help)
    ui/ParameterControls.*      slider / knob / toggle / choice bound to parameters, host gestures
    ui/ControlRow.*             ControlGroups left to right; ParameterGroup
    ui/TabbedPanel.*            the bottom panel: switchable PanelTabs, selected tab saved
  meter/                        the metering feature (namespace asx::meter)
    MeterSection.*              processor side: both engines, layout, transport resets, hold state
    MeterConfig.h               kMaxChannels = 64
    ChannelLayoutInfo.*         host layout -> channel names and BS.1770 loudness weights
    MeterSettings.h             the meter's saved, non-automatable settings + validation (no JUCE)
    MeterHoldState.h            max readouts that survive closing the editor
    dsp/MeterEngine.*           one meter: level + true peak + loudness, lock-free audio <-> UI
    dsp/LevelMeter.*            peak + RMS (sliding window, exact or 1 ms history; exponential)
    dsp/TruePeakDetector.*      BS.1770 4x oversampled true peak (SSE2 / NEON / scalar)
    dsp/LoudnessMeter.*         M/S/I, LRA on top of asx::dsp (gating histograms; no allocation)
    dsp/MeterScale.h            dB mapping, ticks, readouts, ballistics (no JUCE)
    ui/MeterUi.*                editor side: both views, dialog, menu items; resets act on both
    ui/MeterView.*              draws one meter with ImPlot
    ui/MeterSettingsDialog.*    the Meter Settings dialog, one function per tab
    ui/MeterAction.h            requests from the meter UI (reset holds / loudness)
  third_party/                  vendored Dear ImGui / ImPlot / imgui-knobs, see VENDORED.md
tests/
  framework/                    test harness, allocation counter, headless ImGui; widget,
                                parameter, processing and tab tests
  features/                     channel strip: insert slot, latency, both bypasses
  framework/state/              EditorState and StateStore unit tests (no JUCE)
  dsp/                          unit tests of the shared DSP (no JUCE)
  meter/                        unit tests (no JUCE); meter/ui: headless ImGui tests
  app/                          host tests: real processor and editor
  bench/                        metering benchmark
  MANUAL.md                     manual DAW checklist
```

Conventions: namespaces follow the folders; includes are relative to `Source/`
(`"meter/dsp/LevelMeter.h"`); `dsp/`, `meter/dsp` and `meter/MeterSettings.h` don't use JUCE, so
the unit tests build without it. The plugin is named only in `xmake.lua` and
`app/PluginIdentity.h`.

Processing: the processor runs a `features::ChannelStrip` between the input and output
meters. The strip is shared by every plugin made from the template; the plugin's own
processing goes in its insert slot, a `fw::FeatureChain core` owned by the processor:

```
input meter -> input gain -> [core: this plugin's features] -> output gain -> Plugin Bypass -> output meter
```

The dry signal is the strip's input, delayed to line up with the output, so Plugin Bypass
(and later dry/wet, delta) compare against the untouched input. Later strip stages (polarity,
high-pass, width, pan, sample delay, dry/wet, delta, loudness match) go inside the strip, not
in the core. To add a feature to the plugin (e.g. a compressor):

1. `Source/features/<name>/<Name>Feature.h/.cpp`: its parameter specs, and a class deriving
   from `fw::Feature` (`bind`, `prepare`, `process`; `latencySamples` for look-ahead or
   linear phase, `alignmentSamples` for a deliberate delay the host should not compensate).
2. Add its specs to `app/Parameters.h` (after the strip's).
3. Add a member and one `core.add (...)` line in the `PluginProcessor` constructor, in order.
   A group of features can be its own `FeatureChain`, added to `core` like any feature.
   The strip reports the total latency to the host and gives every feature the aligned dry
   input.
4. UI: a `fw::ui::PanelTab` (see `features/channelstrip/ui/ChannelStripUi`) added to
   `bottomPanel` in `PluginEditor`, or a group on an existing tab.
5. Tests: DSP in `tests/framework/ProcessingTests.cpp` / `tests/features/` style; controls
   are covered by the headless UI harness.

Two bypasses, for different purposes:
- **Host Bypass** is the plugin's `getBypassParameter()`: the parameter hosts wire to their
  own bypass button. Not automatable and not in the parameter list. When on, nothing runs:
  the input passes through, delayed by the reported latency only. Supplying it stops JUCE's
  VST3 wrapper adding an anonymous "Bypass" parameter of its own.
- **Plugin Bypass** is an ordinary, automatable parameter at the end of the strip: a 10 ms
  crossfade to the aligned dry input. Later it can do things the host's cannot (loudness
  matching while bypassed).

Parameters (automatable, host-visible) are JUCE parameters in one
AudioProcessorValueTreeState. To add one:

1. Declare its spec next to the feature that uses it, e.g.
   `inline const fw::params::FloatSpec inputGain { .id = "inputGain", .name = "Input Gain",
   .range = fw::params::ranges::linear (-24.0f, 24.0f, 0.01f), .unit = "dB",
   .format = fw::params::format::decibels(), .toProcessing = fw::params::convert::decibelsToGain };`
2. Add it to the list in `app/Parameters.h`.
3. Audio thread: a `fw::params::FloatRef` bound once (`ref.bind (params, inputGain)`), read
   with `ref.get()` / `ref.processed()` in `processBlock`.
4. UI: `parameterControls.knob ("inputGain")` (or `slider`, `toggle`, `choice`) in a panel.
   Edits are host gestures, delivered on the message thread.

IDs and version hints are permanent once released. Settings that only change what is shown
(like the meter options) are not parameters: they are a StateStore section.

Saved state: one XML document per instance, written by `fw::state::PluginStateSerializer`:
the root is named after the plugin (`SimpleMeter3State`, with `stateVersion`), and holds
`Parameters` (the APVTS), `MeterSettings` and `Editor` (size, preferences, dock layout).
Missing sections and keys load as defaults; values are validated on load. There is no
migration from older formats (the plugin is unreleased): bump the version in
`app/PluginProcessor.cpp` when the meaning of a saved key changes.

Header-only code is kept for templates, small value types and hot inline helpers
(`meter/dsp/MeterScale.h`, `framework/params/ParameterRef.h`, `framework/ui/Scoped.h`);
everything else is a `.h` / `.cpp` pair named after its main class.

## Starting a new plugin from this template

1. **Identity** (`xmake.lua`): `plugin_name`, `product_name`, `company`, `bundle_id`, and
   a new `plugin_code` (keep `manufacturer_code` for plugins of the same company). Hosts
   identify plugins by these codes, so a copy that keeps SimpleMeter3's `Gqc3` would replace
   it in sessions; the build only refuses JUCE's own placeholders (`Manu` / `Abcd`).
   `app/PluginIdentity.h` derives the window title, state tag and environment-variable
   prefix from the name.
2. **Remove what is SimpleMeter3's**: `Source/meter/` and `tests/meter/` (and the meter
   members, menu items and state section in `app/`), unless the new plugin meters too.
   Keep `framework/`, `dsp/`, `features/`.
3. **Processing**: add the plugin's features to `core` in the `PluginProcessor` constructor
   (*Processing* above); add their specs to `app/Parameters.h`. The channel strip stays
   around them.
4. **UI**: one `fw::ui::PanelTab` per page of controls, added to `bottomPanel` in
   `PluginEditor`; the plugin's main view goes where the meters are drawn in `drawFrame`.
   Menu items in `app/MainMenuBar`.
5. **Saved state**: non-automatable settings as a struct with `sanitised()`,
   `toKeyValues()`, `fromKeyValues()` (see `meter/MeterSettings.h`) in a `StateStore`,
   registered with the `PluginStateSerializer` in the processor constructor. Keep
   `kStateVersion` at 1 until the plugin is released.
6. **Tests**: keep `tests/framework/`, `tests/dsp/`, `tests/features/`; adapt `tests/app/`
   (layouts, state round trip, `processBlock` allocation test); add DSP tests in the style of
   `tests/features/ChannelStripTests.cpp`.
7. **Manual checks**: start a new `tests/MANUAL.md` from the generic rows (editor lifecycle,
   resizing, keyboard focus, automation, both bypasses, state save/load).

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
    -- optional: third_party_sources (compiled without warnings), includedirs,
    -- warnings = false (project sources get -Wall -Wextra / /W4 by default)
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
