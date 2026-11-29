--[[
    Plugin / app bundle helpers: output locations, Info.plist, code signing and
    the optional "copy plugin after build" step.
]]

-- Architecture folder names used inside VST3 bundles on Linux and Windows.
local function _vst3_arch(target)
    local arch = target:arch()
    if target:is_plat("linux") then
        return (arch == "arm64" or arch == "arm64-v8a") and "aarch64" or arch
    end
    return (arch == "x64") and "x86_64" or arch
end

-- Where the final binary of a wrapper target goes. Returns (bundledir, targetdir, filename).
--   VST3        <name>.vst3/Contents/<MacOS|arch-linux|arch-win>/<name>[.so|.vst3]
--   AU          <name>.component/Contents/MacOS/<name>
--   Standalone  <name>.app/Contents/MacOS/<name>  (macOS)  or  <name>[.exe]
function layout(target, format, name, outdir)
    local mac = target:is_plat("macosx")
    if format == "VST3" then
        local bundle = path.join(outdir, name .. ".vst3")
        if mac then
            return bundle, path.join(bundle, "Contents", "MacOS"), name
        elseif target:is_plat("windows", "mingw") then
            return bundle, path.join(bundle, "Contents", _vst3_arch(target) .. "-win"), name .. ".vst3"
        else
            return bundle, path.join(bundle, "Contents", _vst3_arch(target) .. "-linux"), name .. ".so"
        end
    elseif format == "AU" then
        local bundle = path.join(outdir, name .. ".component")
        return bundle, path.join(bundle, "Contents", "MacOS"), name
    elseif format == "Standalone" and mac then
        local bundle = path.join(outdir, name .. ".app")
        return bundle, path.join(bundle, "Contents", "MacOS"), name
    end
    return nil, outdir, target:is_plat("windows", "mingw") and (name .. ".exe") or name
end

local function _plist_value(v, indent)
    if type(v) == "boolean" then
        return v and "<true/>" or "<false/>"
    elseif type(v) == "number" then
        return "<integer>" .. tostring(v) .. "</integer>"
    elseif type(v) == "table" and v[1] ~= nil then
        local items = {}
        for _, item in ipairs(v) do
            table.insert(items, indent .. "    " .. _plist_value(item, indent .. "    "))
        end
        return "<array>\n" .. table.concat(items, "\n") .. "\n" .. indent .. "</array>"
    elseif type(v) == "table" then
        local items = {}
        for _, k in ipairs(table.orderkeys(v)) do
            table.insert(items, indent .. "    <key>" .. k .. "</key>")
            table.insert(items, indent .. "    " .. _plist_value(v[k], indent .. "    "))
        end
        return "<dict>\n" .. table.concat(items, "\n") .. "\n" .. indent .. "</dict>"
    end
    return "<string>" .. tostring(v) .. "</string>"
end

-- Info.plist + PkgInfo for a macOS bundle.
function write_macos_bundle_info(bundledir, format, cfg)
    local is_app = format == "Standalone"
    local info = {
        CFBundleDevelopmentRegion = "English",
        CFBundleExecutable = cfg.product_name,
        CFBundleIdentifier = cfg.bundle_id,
        CFBundleInfoDictionaryVersion = "6.0",
        CFBundleName = cfg.product_name,
        CFBundleDisplayName = cfg.product_name,
        CFBundlePackageType = is_app and "APPL" or "BNDL",
        CFBundleSignature = "????",
        CFBundleShortVersionString = cfg.version,
        CFBundleVersion = cfg.version,
        NSHumanReadableCopyright = cfg.company,
        NSHighResolutionCapable = true,
        LSMinimumSystemVersion = cfg.macos_min,
    }
    if is_app then
        info.NSPrincipalClass = "NSApplication"
        info.NSMicrophoneUsageDescription = "This app requires audio input."
    elseif format == "AU" then
        info.AudioComponents = {{
            name = cfg.manufacturer .. ": " .. cfg.plugin_name,
            description = cfg.description,
            factoryFunction = cfg.au_export_prefix .. "Factory",
            manufacturer = cfg.manufacturer_code,
            type = cfg.au_main_type,
            subtype = cfg.plugin_code,
            version = tonumber(import("juce.codegen").version_code(cfg.version)),
            resourceUsage = {["network.client"] = true, ["temporary-exception.files.all.read-write"] = true},
        }}
    end
    local xml = '<?xml version="1.0" encoding="UTF-8"?>\n'
        .. '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n'
        .. '<plist version="1.0">\n' .. _plist_value(info, "") .. '\n</plist>\n'
    io.writefile(path.join(bundledir, "Contents", "Info.plist"), xml)
    io.writefile(path.join(bundledir, "Contents", "PkgInfo"), (is_app and "APPL" or "BNDL") .. "????")
end

-- Ad-hoc sign the bundle: Apple Silicon refuses to load unsigned code.
function codesign(bundledir)
    os.vrunv("codesign", {"--force", "--sign", "-", bundledir})
end

-- Per-user plugin folders used by the optional copy step.
local function _install_dir(format)
    local home = os.getenv("HOME") or ""
    if is_host("macosx") then
        local folders = {VST3 = "VST3", AU = "Components"}
        return folders[format] and path.join(home, "Library", "Audio", "Plug-Ins", folders[format])
    elseif is_host("windows") and format == "VST3" then
        return path.join(os.getenv("LOCALAPPDATA"), "Programs", "Common", "VST3")
    elseif format == "VST3" then
        return path.join(home, ".vst3")
    end
end

function copy_to_plugin_folder(bundledir, format)
    local dest = _install_dir(format)
    if dest then
        os.mkdir(dest)
        local installed = path.join(dest, path.filename(bundledir))
        os.tryrm(installed)
        os.cp(bundledir, installed, {symlink = true})
        cprint("${dim}copied %s -> %s", path.filename(bundledir), dest)
    end
end
