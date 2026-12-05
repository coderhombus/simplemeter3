--[[
    simplemeter3 build script.

        xmake                    build (debug by default)
        xmake f -m release       switch to release, then `xmake`
        xmake run simplemeter3_Standalone
        xmake xcode              generate an Xcode project (macOS)

    Plugins end up in build/artefacts/<mode>/<format>/.
    Everything project-specific lives in this file; the generic JUCE support is
    in xmake/juce.lua and xmake/modules/juce/.
]]

set_project("simplemeter3")
set_version("1.0.0")
set_xmakever("2.9.0")

add_rules("mode.debug", "mode.release")
set_defaultmode("debug")

-- Path to your JUCE installation (the folder containing `modules/`).
-- To override it on one machine without editing this file, use either:
--     xmake f --juce_dir=/path/to/JUCE
--     export JUCE_DIR=/path/to/JUCE
local JUCE_DIR = "/Applications/JUCE"

includes("xmake/juce.lua")

juce_plugin({
    name    = "simplemeter3",
    juce_dir = JUCE_DIR,

    -- Plugin identity: the only place the plugin is named. Source/app/PluginIdentity.h
    -- derives everything code-level (window title, state tag, env-var prefix) from it.
    -- The codes are what DAWs use to recognise the plugin: keep them stable once released,
    -- and give every new plugin its own (the build refuses JUCE's placeholders).
    plugin_name       = "SimpleMeter3",   -- shown by hosts
    product_name      = "SimpleMeter3",   -- bundle file name
    company           = "asx",
    version           = "1.0.0",
    bundle_id         = "com.asx.simplemeter3",
    manufacturer_code = "Asxa",
    plugin_code       = "Gqc3",
    vst3_categories   = "Fx",

    -- Formats to build: "VST3", "AU" (macOS), "Standalone".
    formats = {"VST3", "Standalone"},

    -- Copy plugins to ~/Library/Audio/Plug-Ins (macOS) or ~/.vst3 (Linux) after
    -- every build, like Projucer's Xcode exporter did, so DAWs load the fresh build.
    -- Override once with `xmake f --copy_plugins=n`.
    copy_plugins = true,

    -- JUCE modules (dependencies are added automatically).
    modules = {
        "juce_audio_basics",
        "juce_audio_devices",
        "juce_audio_formats",
        "juce_audio_plugin_client",
        "juce_audio_processors",
        "juce_audio_processors_headless",
        "juce_audio_utils",
        "juce_core",
        "juce_data_structures",
        "juce_dsp",
        "juce_events",
        "juce_graphics",
        "juce_gui_basics",
        "juce_gui_extra",
        "juce_opengl",
    },

    -- JUCE module options and other preprocessor definitions.
    defines = {
        "JUCE_STRICT_REFCOUNTEDPOINTER=1",
        "JUCE_VST3_CAN_REPLACE_VST2=0",
        -- Dear ImGui configuration (thread-local context): replaces imgui/core/imconfig.h.
        "IMGUI_USER_CONFIG=\"framework/imgui/ImGuiUserConfig.h\"",
    },

    cxx_standard = "c++20",
    macos_min    = "12.0",

    -- Project sources (compiled with warnings) and the bundled Dear ImGui / ImPlot /
    -- imgui-knobs (compiled without, see Source/third_party/VENDORED.md).
    sources             = {"Source/app/**.cpp", "Source/dsp/**.cpp", "Source/features/**.cpp", "Source/framework/**.cpp", "Source/meter/**.cpp"},
    third_party_sources = {"Source/third_party/**.cpp"},
    headers             = {"Source/**.h"},
    includedirs         = {"Source"},

    -- Files embedded as BinaryData::<name> (e.g. BinaryData::RobotoVariableFont_wdthwght_ttf).
    resources = {"Assets/fonts/Roboto-VariableFont_wdth,wght.ttf"},
})

------------------------------------------------------------------------------
-- Unit tests for the JUCE-independent code (Source/dsp, Source/meter/dsp, settings, state).
-- No JUCE needed:   xmake build simplemeter3_Tests && xmake run simplemeter3_Tests
-- or:               xmake test
-- Thread sanitizer: xmake f -m debug --policies=build.sanitizer.thread && xmake test
------------------------------------------------------------------------------
target("simplemeter3_Tests")
    set_kind("binary")
    set_default(false)
    set_languages("c++20")
    add_files("tests/framework/TestMain.cpp", "tests/framework/state/*.cpp", "tests/meter/*.cpp", "tests/dsp/*.cpp")
    add_files("Source/dsp/*.cpp", "Source/meter/dsp/*.cpp") -- the JUCE-free DSP under test
    add_includedirs("Source", "tests")
    if is_plat("windows") then
        add_cxflags("/W4")
    else
        add_cxflags("-Wall", "-Wextra", "-Wshadow", "-Wconversion")
        add_syslinks("pthread")
    end
    add_tests("default")
target_end()

------------------------------------------------------------------------------
-- Metering cost per feature (ns per sample and channel). Use a release build:
--   xmake f -m release && xmake build simplemeter3_Bench && xmake run simplemeter3_Bench
------------------------------------------------------------------------------
target("simplemeter3_Bench")
    set_kind("binary")
    set_default(false)
    set_languages("c++20")
    add_files("tests/bench/*.cpp", "Source/dsp/*.cpp", "Source/meter/dsp/*.cpp")
    add_includedirs("Source")
    if not is_plat("windows") then
        add_syslinks("pthread")
    end
target_end()

------------------------------------------------------------------------------
-- Integration tests with JUCE: real processor + editor (state, layouts, metering,
-- editor lifecycle). Editor tests need a display; they are skipped without one.
--   xmake build simplemeter3_HostTests && xmake run simplemeter3_HostTests
------------------------------------------------------------------------------
target("simplemeter3_HostTests")
    set_kind("binary")
    set_default(false)
    set_languages("c++20")
    add_deps("simplemeter3_SharedCode")
    add_files("tests/app/*.cpp", "tests/meter/ui/*.cpp", "tests/framework/*Tests.cpp", "tests/features/*.cpp")
    add_includedirs("tests")
    add_defines("JucePlugin_Build_Standalone=0", "JucePlugin_Build_VST3=0")
target_end()
