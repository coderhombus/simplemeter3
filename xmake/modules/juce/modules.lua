--[[
    JUCE module discovery.

    Reads the `BEGIN_JUCE_MODULE_DECLARATION` block of each JUCE module header,
    resolves module dependencies, and works out which source files to compile
    for the current platform. This mirrors what Projucer / JUCE's CMake
    support do (see JUCE/extras/Build/CMake/JUCEModuleSupport.cmake).
]]

-- Platform suffixes used by JUCE module source files, e.g. juce_core_mac.mm.
local platform_suffixes = {
    android = "android",
    ios     = "iphoneos",
    linux   = "linux",
    mac     = "macosx",
    osx     = "macosx",
    windows = "windows",
}

-- Parse the module declaration block into a table of key -> list of words.
local function _parse_declaration(header)
    local info = {}
    local inblock = false
    local key
    for line in io.lines(header) do
        if not inblock then
            inblock = line:find("BEGIN_JUCE_MODULE_DECLARATION", 1, true) ~= nil
        elseif line:find("END_JUCE_MODULE_DECLARATION", 1, true) then
            break
        else
            local k, rest = line:match("^%s*([%a]+):%s*(.*)$")
            if k then
                key, line = k, rest
            end
            if key then
                info[key] = info[key] or {}
                for word in line:gmatch("[^%s,]+") do
                    table.insert(info[key], word)
                end
            end
        end
    end
    return info
end

-- Load a single module: its path, header and declaration.
function load(modulesdir, name)
    local dir = path.join(modulesdir, name)
    local header = path.join(dir, name .. ".h")
    if not os.isfile(header) then
        header = header .. "pp"
    end
    if not os.isfile(header) then
        raise("JUCE module '%s' not found in %s", name, modulesdir)
    end
    local decl = _parse_declaration(header)
    return {name = name, dir = dir, header = header, decl = decl}
end

-- Resolve the requested modules plus all their dependencies, in dependency order.
function resolve(modulesdir, names)
    local result, seen = {}, {}
    local function visit(name)
        if seen[name] then return end
        seen[name] = true
        local mod = load(modulesdir, name)
        for _, dep in ipairs(mod.decl.dependencies or {}) do
            visit(dep)
        end
        table.insert(result, mod)
    end
    for _, name in ipairs(names) do
        visit(name)
    end
    return result
end

-- Should this file be built on the given platform (based on its suffix)?
local function _matches_platform(file, plat)
    local base = path.basename(file):lower()
    for suffix, p in pairs(platform_suffixes) do
        if base:endswith("_" .. suffix) and p ~= plat then
            return false
        end
    end
    return true
end

-- The top-level compile units of a module, e.g. juce_core.cpp or juce_core.mm.
-- On Apple platforms a .mm file replaces the .cpp file with the same name.
-- `prefix` limits the files to a name prefix (used for plugin wrappers).
function sources(mod, plat, prefix)
    prefix = prefix or mod.name
    local apple = plat == "macosx" or plat == "iphoneos"
    local files = {}
    for _, file in ipairs(os.files(path.join(mod.dir, prefix .. "*"))) do
        local ext = path.extension(file)
        local keep = ext == ".c" or ext == ".cpp" or ext == ".cc" or ext == ".cxx"
        if apple then
            if ext == ".mm" or ext == ".m" then
                keep = true
            elseif ext == ".cpp" and os.isfile(file:sub(1, -5) .. ".mm") then
                keep = false
            end
        end
        if keep and _matches_platform(file, plat) then
            table.insert(files, file)
        end
    end
    table.sort(files)
    return files
end
