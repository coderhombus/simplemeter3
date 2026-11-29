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

    -- Plugin identity. The codes are what DAWs use to recognise the plugin,
    -- so keep them stable (these are the values Projucer generated).
    company           = "asx",
    version           = "1.0.0",
    bundle_id         = "com.asx.simplemeter3",
    manufacturer_code = "Manu",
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
    },

    cxx_standard = "c++20",
    macos_min    = "12.0",

    -- Source files (includes the bundled Dear ImGui / ImPlot / imgui-knobs).
    sources = {"Source/**.cpp"},
    headers = {"Source/**.h"},

    -- Files embedded as BinaryData::<name> (e.g. BinaryData::RobotoVariableFont_wdthwght_ttf).
    resources = {"Assets/fonts/*.ttf"},
})
