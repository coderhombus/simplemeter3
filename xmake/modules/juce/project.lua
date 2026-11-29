--[[
    Target setup for JUCE plugins. Called from the on_load / after_build hooks
    declared in xmake/juce.lua.

    Layout (same split as Projucer and JUCE's CMake support):

      <name>_SharedCode   static library: your sources + JUCE modules + BinaryData
      <name>_VST3         plugin wrapper, links SharedCode -> <name>.vst3
      <name>_AU           plugin wrapper (macOS)            -> <name>.component
      <name>_Standalone   app wrapper                       -> <name>(.app)
]]

import("core.project.config")
import("core.project.depend")
import("lib.detect.pkgconfig")
import("juce.modules")
import("juce.codegen")
import("juce.bundle")

-- Files from each plugin client that implement a given wrapper format.
local wrapper_prefixes = {
    VST3       = "juce_audio_plugin_client_VST3",
    AU         = "juce_audio_plugin_client_AU_",
    Standalone = "juce_audio_plugin_client_Standalone",
}

local all_formats = {"AU", "AUv3", "AAX", "LV2", "Standalone", "Unity", "VST", "VST3"}

-- Find the JUCE installation: --juce_dir option, then $JUCE_DIR, then the default from xmake.lua.
function juce_dir(cfg)
    local candidates = table.unique(table.join(get_config("juce_dir") or {}, os.getenv("JUCE_DIR") or {}, cfg.juce_dir_defaults))
    for _, dir in ipairs(candidates) do
        dir = path.absolute(dir:gsub("^~", os.getenv("HOME") or "~"), os.projectdir())
        if os.isfile(path.join(dir, "modules", "juce_core", "juce_core.h")) then
            return dir
        end
    end
    raise("JUCE not found. Tried: %s\n"
       .. "Set the path with `xmake f --juce_dir=/path/to/JUCE`, the JUCE_DIR environment "
       .. "variable, or JUCE_DIR in xmake.lua.", table.concat(candidates, ", "))
end

-- 'Manu' -> 0x4d616e75
local function _fourcc(code, what)
    if #code ~= 4 then
        raise("%s code '%s' must be exactly 4 characters", what, code)
    end
    return string.format("0x%02x%02x%02x%02x", code:byte(1, 4))
end

local function _bool(v) return v and 1 or 0 end

-- The JucePlugin_* macros that Projucer wrote into JucePluginDefines.h.
local function _plugin_defines(cfg)
    local code = _fourcc(cfg.plugin_code, "Plugin")
    local manu = _fourcc(cfg.manufacturer_code, "Manufacturer")
    return {
        "JucePlugin_Name=\"" .. cfg.plugin_name .. "\"",
        "JucePlugin_Desc=\"" .. cfg.description .. "\"",
        "JucePlugin_Manufacturer=\"" .. cfg.manufacturer .. "\"",
        "JucePlugin_ManufacturerWebsite=\"" .. cfg.website .. "\"",
        "JucePlugin_ManufacturerEmail=\"" .. cfg.email .. "\"",
        "JucePlugin_ManufacturerCode=" .. manu,
        "JucePlugin_PluginCode=" .. code,
        "JucePlugin_IsSynth=" .. _bool(cfg.is_synth),
        "JucePlugin_WantsMidiInput=" .. _bool(cfg.needs_midi_input),
        "JucePlugin_ProducesMidiOutput=" .. _bool(cfg.needs_midi_output),
        "JucePlugin_IsMidiEffect=" .. _bool(cfg.is_midi_effect),
        "JucePlugin_EditorRequiresKeyboardFocus=" .. _bool(cfg.editor_wants_keyboard_focus),
        "JucePlugin_Version=" .. cfg.version,
        "JucePlugin_VersionCode=" .. codegen.version_code(cfg.version),
        "JucePlugin_VersionString=\"" .. cfg.version .. "\"",
        "JucePlugin_VSTUniqueID=JucePlugin_PluginCode",
        "JucePlugin_VSTCategory=" .. (cfg.is_synth and "kPlugCategSynth" or "kPlugCategEffect"),
        "JucePlugin_Vst3Category=\"" .. cfg.vst3_categories .. "\"",
        "JucePlugin_AUMainType='" .. cfg.au_main_type .. "'",
        "JucePlugin_AUSubType=JucePlugin_PluginCode",
        "JucePlugin_AUExportPrefix=" .. cfg.au_export_prefix,
        "JucePlugin_AUExportPrefixQuoted=\"" .. cfg.au_export_prefix .. "\"",
        "JucePlugin_AUManufacturerCode=JucePlugin_ManufacturerCode",
        "JucePlugin_CFBundleIdentifier=" .. cfg.bundle_id,
        "JucePlugin_VSTNumMidiInputs=16",
        "JucePlugin_VSTNumMidiOutputs=16",
        "JucePlugin_Enable_ARA=0",
        "JUCE_STANDALONE_APPLICATION=JucePlugin_Build_Standalone",
    }
end

-- JucePlugin_Build_<format>=0/1 for every format JUCE knows about.
local function _build_flags(enabled)
    local flags = {}
    for _, format in ipairs(all_formats) do
        table.insert(flags, "JucePlugin_Build_" .. format .. "=" .. _bool(table.contains(enabled, format)))
    end
    return flags
end

-- Compiler/linker flags shared by every target of the plugin.
local function _common_flags(target, cfg)
    if target:is_plat("windows") then
        target:add("cxflags", "/bigobj", "/utf-8", {public = true})
    else
        target:add("cxflags", "-fPIC", "-fvisibility=hidden", {public = true})
        target:add("cxxflags", "-fvisibility-inlines-hidden", {public = true})
    end
    if target:is_plat("macosx") then
        -- JUCE's Objective-C++ uses manual reference counting; xmake enables ARC by default.
        target:add("mxflags", "-fno-objc-arc", {public = true, force = true})
        -- (The deployment target is passed to xmake as target_minver, see juce.lua.)
        if get_config("universal") then
            for _, kind in ipairs({"cxflags", "mxflags", "ldflags", "shflags"}) do
                target:add(kind, "-arch", "arm64", "-arch", "x86_64", {public = true, force = true})
            end
        end
    end
end

-- Platform libraries/frameworks declared by a JUCE module.
local function _module_links(target, mod)
    local decl = mod.decl
    if target:is_plat("macosx") then
        target:add("frameworks", decl.OSXFrameworks, {public = true})
        for _, fw in ipairs(table.join(decl.WeakOSXFrameworks or {}, decl.WeakMacOSFrameworks or {})) do
            target:add("ldflags", "-Wl,-weak_framework," .. fw, {public = true, force = true})
            target:add("shflags", "-Wl,-weak_framework," .. fw, {public = true, force = true})
        end
    elseif target:is_plat("linux", "bsd") then
        target:add("syslinks", decl.linuxLibs, {public = true})
        for _, pkg in ipairs(decl.linuxPackages or {}) do
            local info = pkgconfig.libinfo(pkg)
            if not info then
                raise("pkg-config package '%s' (needed by %s) not found; install its -dev package", pkg, mod.name)
            end
            target:add("includedirs", info.includedirs, {public = true})
            target:add("linkdirs", info.linkdirs, {public = true})
            target:add("syslinks", info.links, {public = true})
        end
    elseif target:is_plat("windows", "mingw") then
        target:add("syslinks", decl.windowsLibs, {public = true})
    end
end

-- SDKs bundled inside JUCE that the module or plugin wrapper sources include.
local function _bundled_sdks(target, modulesdir)
    for _, sdk in ipairs({
        "juce_audio_processors_headless/format_types/VST3_SDK",
        "juce_audio_processors/format_types/VST3_SDK", -- JUCE < 8.0.9
        "juce_audio_processors_headless/format_types/LV2_SDK",
        "juce_audio_processors/format_types/LV2_SDK",
    }) do
        local dir = path.join(modulesdir, sdk)
        if os.isdir(dir) then
            target:add("includedirs", dir, {public = true})
        end
    end
end

function load_shared_code(target, cfg)
    local modulesdir = path.join(juce_dir(cfg), "modules")
    local mods = modules.resolve(modulesdir, cfg.modules)
    local gendir = path.join(config.builddir(), "JuceLibraryCode", cfg.name)

    target:data_set("juce.modulesdir", modulesdir)
    target:add("includedirs", modulesdir, gendir, {public = true})
    _bundled_sdks(target, modulesdir)
    _common_flags(target, cfg)

    -- JUCE modules: compile units, link dependencies and availability macros.
    for _, mod in ipairs(mods) do
        if mod.name ~= "juce_audio_plugin_client" then -- compiled by each wrapper instead
            for _, file in ipairs(modules.sources(mod, target:plat())) do
                target:add("files", file)
            end
        end
        _module_links(target, mod)
        target:add("defines", "JUCE_MODULE_AVAILABLE_" .. mod.name .. "=1", {public = true})
        if mod.name == "juce_gui_extra" then
            local pkg = path.join(mod.dir, "native", "typescript", "webview-interop", "package.json")
            local version = os.isfile(pkg) and io.readfile(pkg):match('"version"%s*:%s*"([^"]+)"')
            if version then
                target:add("defines", "JUCE_WEBVIEW_INTEROP_LIBRARY_VERSION=\"" .. version .. "\"", {public = true})
            end
        end
    end

    -- Preprocessor setup.
    target:add("defines", "JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1", {public = true})
    target:add("defines", is_mode("debug") and {"DEBUG=1", "_DEBUG=1"} or {"NDEBUG=1", "_NDEBUG=1"}, {public = true})
    if target:is_plat("linux", "bsd") then
        -- Like JUCE's CMake: no libcurl / WebKitGTK unless you opt in via `defines`.
        target:add("defines", "LINUX=1", "JUCE_USE_CURL=0", "JUCE_WEB_BROWSER=0", {public = true})
    end
    target:add("defines", _plugin_defines(cfg), {public = true})
    target:add("defines", cfg.defines, {public = true})
    target:add("defines", "JUCE_SHARED_CODE=1", _build_flags(cfg.formats))

    -- Generated sources (what used to live in JuceLibraryCode/).
    local resources = {}
    for _, pattern in ipairs(cfg.resources) do
        table.join2(resources, os.files(path.absolute(pattern, os.projectdir())))
    end
    if #resources > 0 then
        depend.on_changed(function ()
            codegen.binary_data(gendir, resources)
        end, {dependfile = path.join(gendir, "BinaryData.d"), files = resources})
        target:add("files", path.join(gendir, "BinaryData.cpp"))
        target:add("defines", "JUCE_TARGET_HAS_BINARY_DATA=1", {public = true})
    end
    codegen.juce_header(gendir, cfg, mods, #resources > 0)
end

function load_wrapper(target, cfg, format)
    local modulesdir = path.join(juce_dir(cfg), "modules")
    local client = modules.load(modulesdir, "juce_audio_plugin_client")
    for _, file in ipairs(modules.sources(client, target:plat(), wrapper_prefixes[format])) do
        target:add("files", file)
    end
    target:add("defines", _build_flags({format}))

    -- Output location: build/artefacts/<mode>/<format>/...
    local outdir = path.join(config.builddir(), "artefacts", config.mode(), format)
    local bundledir, targetdir, filename = bundle.layout(target, format, cfg.product_name, outdir)
    target:set("targetdir", targetdir)
    target:set("filename", filename)
    target:data_set("juce.bundledir", bundledir)
    if bundledir then
        target:add("cleanfiles", bundledir)
    end

    if target:is_plat("macosx") then
        if format ~= "Standalone" then
            -- macOS plugins are Mach-O bundles (-bundle), not dylibs.
            target:set("kind", "binary")
            target:add("ldflags", "-bundle", {force = true})
        end
        if format == "AU" then
            target:add("includedirs", path.join(client.dir, "AU"))
            target:add("frameworks", "AudioUnit", "CoreAudioKit")
        end
    elseif target:is_plat("linux", "bsd") and format ~= "Standalone" then
        target:add("ldflags", "-Wl,--no-undefined", {force = true})
    end
end

function finish_wrapper(target, cfg, format)
    local bundledir = target:data("juce.bundledir")
    if bundledir and target:is_plat("macosx") then
        bundle.write_macos_bundle_info(bundledir, format, cfg)
        bundle.codesign(bundledir)
    end
    if get_config("copy_plugins") and format ~= "Standalone" and bundledir then
        bundle.copy_to_plugin_folder(bundledir, format)
    end
end
