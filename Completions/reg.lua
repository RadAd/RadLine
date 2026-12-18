-- reg: subcommands, registry keys (HKCU\Software\...), each subcommand's own options,
-- value types for /t, and files for import/export/save/load/restore

local subcommands = {
    "query", "add", "delete", "copy", "save", "load",
    "unload", "restore", "compare", "export", "import", "flags"
}

local options = {
    query   = { "/v", "/ve", "/s", "/se", "/f", "/k", "/d", "/c", "/e", "/t", "/z" },
    add     = { "/v", "/ve", "/t", "/s", "/d", "/f" },
    delete  = { "/v", "/ve", "/va", "/f" },
    copy    = { "/s", "/f" },
    save    = { "/y" },
    compare = { "/v", "/ve", "/s", "/oa", "/od", "/os", "/on" },
    export  = { "/y" },
}

local function Options(params, p)
    local o = {}
    table.append(o, options[(params[2] or ""):lower()] or {}, { "/reg:32", "/reg:64", "/?" })
    return o
end

local types = { "REG_SZ", "REG_MULTI_SZ", "REG_EXPAND_SZ", "REG_DWORD", "REG_QWORD", "REG_BINARY", "REG_NONE" }

-- Which arguments are registry keys and which are files, by subcommand
local key_args  = { copy = { [3] = true, [4] = true }, compare = { [3] = true, [4] = true } }
local file_args = { import = 3, export = 4, save = 4, load = 4, restore = 4 }

-- Everything that isn't an option or a /t value
local function Arguments(params, p)
    local sub = (params[2] or ""):lower()
    local s, i = GetParam(params, p)
    if p == 2 then
        return MatchPrefix(subcommands, s), 1
    end
    if sub == "flags" and p >= 4 then           -- reg flags <key> QUERY | SET [flags]
        return MatchPrefix({ "QUERY", "SET", "DONT_VIRTUALIZE", "DONT_SILENT_FAIL", "RECURSE_FLAG" }, s), 1
    end
    if file_args[sub] == p then
        return FindPotentialDefault(params, p)
    end
    if (key_args[sub] or { [3] = true })[p] and sub ~= "import" then
        return FindRegKey(s), i
    end
    return {}, i
end

Completer("reg.exe", OptionCompleter(Options, { ["/t"] = types }, Arguments))
