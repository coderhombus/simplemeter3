--[[
    Reusable JUCE support for xmake: a drop-in replacement for Projucer.

    Usage (see the project's xmake.lua for a complete example):

        includes("xmake/juce.lua")
        juce_plugin({
            name    = "MyPlugin",
            company = "MyCompany",
            formats = {"VST3", "AU", "Standalone"},
            modules = {"juce_audio_utils", "juce_dsp"},
            sources = {"Source/**.cpp"},
        })

    To reuse it in another project, copy this file and the xmake/modules/juce/
    folder. Nothing here is specific to this project.

    What it does:
      * finds an existing JUCE installation (nothing is downloaded or vendored)
      * compiles the JUCE modules you list, plus their dependencies
      * generates JuceHeader.h and BinaryData.h/.cpp like Projucer did
      * builds the plugin wrappers and packages the bundles
        (build/artefacts/<mode>/<format>/)
      * keeps build/compile_commands.json up to date for clangd
        (VS Code, Zed, Gram, and other editors)
      * adds `xmake xcode` to generate an Xcode project that builds with xmake
      * xmake/juce.lldbinit: debugger display formatters for JUCE types
]]

add_moduledirs(path.join(os.scriptdir(), "modules"))

------------------------------------------------------------------------------
-- Options:  xmake f --<option>=<value>     (list them with: xmake f --help)
------------------------------------------------------------------------------

option("juce_dir")
    set_showmenu(true)
    set_category("JUCE")
    set_description("Path to the JUCE installation (the folder containing modules/).",
                    "Overrides $JUCE_DIR and the default in xmake.lua.")
option_end()

option("copy_plugins")
    set_showmenu(true)
    set_category("JUCE")
    set_description("Copy plugins to the user plug-in folder after building",
                    "(~/Library/Audio/Plug-Ins on macOS, ~/.vst3 on Linux).",
                    "Overrides copy_plugins in xmake.lua.")
option_end()

option("universal")
    set_default(false)
    set_showmenu(true)
    set_category("JUCE")
    set_description("macOS only: build universal binaries (arm64 + x86_64).")
option_end()

------------------------------------------------------------------------------
-- Editor support
------------------------------------------------------------------------------

task("xcode")
    set_category("plugin")
    set_menu({usage = "xmake xcode", description = "Generate build/xcode/<name>.xcodeproj that builds with xmake."})
    on_run(function ()
        import("juce.xcode").generate()
    end)
task_end()

------------------------------------------------------------------------------
-- juce_plugin(cfg)
------------------------------------------------------------------------------

-- Fill in Projucer's defaults for anything the project does not set.
local function _with_defaults(cfg)
    if not cfg.name then raise("juce_plugin: 'name' is required") end
    local function default(key, value)
        if cfg[key] == nil then cfg[key] = value end
    end
    default("company", "yourcompany")
    default("version", "1.0.0")
    default("product_name", cfg.name)
    default("plugin_name", cfg.name)
    default("description", cfg.name)
    default("manufacturer", cfg.company)
    default("website", "")
    default("email", "")
    default("bundle_id", "com." .. cfg.company:gsub("[^%w_]", "") .. "." .. cfg.name:gsub("[^%w_]", ""))
    default("manufacturer_code", "Manu")
    default("plugin_code", "Abcd")
    default("formats", {"VST3", "Standalone"})
    default("is_synth", false)
    default("needs_midi_input", false)
    default("needs_midi_output", false)
    default("is_midi_effect", false)
    default("editor_wants_keyboard_focus", false)
    default("vst3_categories", cfg.is_synth and "Instrument" or "Fx")
    default("au_main_type", cfg.is_synth and "aumu" or (cfg.is_midi_effect and "aumi" or "aufx"))
    default("au_export_prefix", cfg.name:gsub("[^%w_]", "") .. "AU")
    default("copy_plugins", false)
    default("using_juce_namespace", false)
    default("cxx_standard", "c++17")
    default("macos_min", "12.0")
    default("modules", {})
    default("defines", {})
    default("sources", {})
    default("third_party_sources", {})
    default("headers", {})
    default("includedirs", {})
    default("warnings", true)
    default("resources", {})
    -- Where to look for JUCE when neither --juce_dir nor $JUCE_DIR is set.
    cfg.juce_dir_defaults = table.join(cfg.juce_dir or {},
        {"~/JUCE", "/Applications/JUCE", "/opt/JUCE", "/usr/local/JUCE", "C:/JUCE"})
    -- JUCE plugins always need the plugin client module.
    if not table.contains(cfg.modules, "juce_audio_plugin_client") then
        table.insert(cfg.modules, "juce_audio_plugin_client")
    end
    return cfg
end

-- Warning flags for the project's own sources (cfg.warnings = false turns them off).
local function _warning_flags()
    if is_plat("windows") then
        return {"/W4"}
    end
    return {"-Wall", "-Wextra"}
end

function juce_plugin(cfg)
    cfg = _with_defaults(cfg)
    local shared = cfg.name .. "_SharedCode"

    -- Keep build/compile_commands.json up to date; clangd finds it automatically.
    -- (Project-wide rule: it must be added from the root xmake.lua's scope, hence here.)
    add_rules("plugin.compile_commands.autoupdate", {outputdir = "build", lsp = "clangd"})

    -- macOS deployment target. xmake's Xcode toolchain turns this into its
    -- `-target <arch>-apple-macosX` flag; other toolchains ignore it.
    set_config("target_minver", cfg.macos_min)

    -- Project default for the copy step; `xmake f --copy_plugins=y/n` overrides it.
    set_config("copy_plugins", cfg.copy_plugins)

    -- Your code, the JUCE modules and BinaryData, compiled once for all formats.
    target(shared)
        set_kind("static")
        set_default(false)
        set_languages(cfg.cxx_standard)
        -- Project sources get warnings; JUCE modules and third_party_sources don't.
        add_files(cfg.sources, {cxflags = cfg.warnings and _warning_flags() or nil})
        if #cfg.third_party_sources > 0 then
            add_files(cfg.third_party_sources)
        end
        add_headerfiles(cfg.headers)
        if #cfg.includedirs > 0 then
            add_includedirs(cfg.includedirs, {public = true})
        end
        on_load(function (target)
            -- JUCE's placeholder codes would make this plugin collide with every other plugin
            -- that kept them (hosts identify plugins by these codes).
            -- keep_placeholder_codes = true opts out.
            if not cfg.keep_placeholder_codes and (cfg.manufacturer_code == "Manu" or cfg.plugin_code == "Abcd") then
                raise("juce_plugin: set a unique manufacturer_code and plugin_code (JUCE's placeholders 'Manu' / 'Abcd' are in use)")
            end
            import("juce.project").load_shared_code(target, cfg)
        end)
    target_end()

    -- One thin wrapper target per plugin format.
    for _, format in ipairs(cfg.formats) do
        target(cfg.name .. "_" .. format)
            set_kind(format == "Standalone" and "binary" or "shared")
            set_languages(cfg.cxx_standard)
            add_deps(shared)
            set_values("juce.name", cfg.name)
            set_values("juce.product", cfg.product_name)
            set_values("juce.format", format)
            set_values("juce.juce_dir_defaults", cfg.juce_dir_defaults)
            on_load(function (target)
                import("juce.project").load_wrapper(target, cfg, format)
            end)
            after_build(function (target)
                import("juce.project").finish_wrapper(target, cfg, format)
            end)
        target_end()
    end
end
