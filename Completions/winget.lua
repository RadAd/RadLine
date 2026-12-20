-- winget: uses winget's own completion ("winget complete"), which knows every subcommand
-- and alias, the options of each subcommand, nested subcommands (source add, pin list)
-- and --source values. About 0.1 s the first time, then cached for a day.
--
-- Package names are skipped by default: completing them searches the online sources and
-- takes 2-5 s. Set RADLINE_WINGET_PACKAGES=1 to complete them anyway (each answer is cached
-- for an hour, so pressing Tab again on the same word is instant).

local win32 = require "lrwin32"

-- Subcommands whose next word is another subcommand, not a package
local nested = { source = true, pin = true, settings = true, config = true, configure = true,
                 dscv3 = true, mcp = true, features = true }

-- Subcommands that take a file
local file_commands = { hash = true, validate = true, import = true, configure = true }

-- Options whose value is a file or folder
local file_options = {
    ["-m"] = true, ["--manifest"] = true, ["-i"] = true, ["--import-file"] = true,
    ["-o"] = true, ["--output"] = true, ["--log"] = true, ["-f"] = true, ["--file"] = true,
    ["-l"] = true, ["--location"] = true, ["-d"] = true, ["--download-directory"] = true,
}

-- Options with a fixed set of values that winget itself doesn't complete
local option_values = {
    ["--scope"] = { "user", "machine" },
    ["-a"] = { "x86", "x64", "arm", "arm64" },
    ["--architecture"] = { "x86", "x64", "arm", "arm64" },
}

-- Options whose value is a package
local package_options = {
    ["--id"] = true, ["--name"] = true, ["--moniker"] = true, ["-q"] = true, ["--query"] = true,
}

local function PackagesEnabled()
    return tonumber(win32.GetEnvironmentVariable("RADLINE_WINGET_PACKAGES") or 0) ~= 0
end

-- One argument for winget's command line parser: in quotes, with any inner quotes as \"
local function arg(s)
    return '"' .. s:gsub('"', '\\"') .. '"'
end

-- seconds: how long to cache the answer
local function WingetComplete(params, p, seconds)
    -- The command line up to and including the word being completed
    local words = { "winget" }
    for j = 2, p do
        local w = (params[j] or ""):gsub('"', '')
        words[#words + 1] = w:find("%s") and ('"' .. w .. '"') or w
    end
    local line = table.concat(words, " ")
    local word = (params[p] or ""):gsub('"', '')
    -- cmd runs this command: the \" in arg() aren't quotes to cmd, so in a word typed in quotes an &, |, < or >
    -- would be outside quotes and run the rest as a command, ^ and % would change it. No completion then.
    if line:find('[&|<>^%%]') then
        return {}
    end
    local cmd = string.format('winget complete --word %s --commandline %s --position %d 2> NUL',
        arg(word), arg(line), #line)
    local f = {}
    for _, l in ipairs(CachedCmdOutput(cmd, seconds)) do
        if l:match("%S%S") or l:match("^%w$") then   -- skip blank lines and progress spinner frames
            f[#f + 1] = l
        end
    end
    return f
end

-- Package lists change; commands and options only with a new winget
local PACKAGES, COMMANDS = 3600, 86400

local function FindPotentialWinget(params, p)
    local s = GetParam(params, p)
    local sub = (params[2] or ""):lower()
    local prev = (params[p - 1] or ""):lower()

    if file_options[prev] then
        return FindPotentialDefault(params, p)
    end
    if option_values[prev] then
        return MatchPrefix(option_values[prev], s), 1
    end

    if package_options[prev] then
        -- An empty word would list every package in the source (17,000+)
        if s ~= "" and PackagesEnabled() then
            return WingetComplete(params, p, PACKAGES), 1
        end
        return {}, 1
    end

    -- Cases winget answers quickly: the subcommand, an option, an empty word,
    -- a nested subcommand, a --source value
    if p == 2 or s == "" or s:sub(1, 1) == "-" or (p == 3 and nested[sub])
       or prev == "-s" or prev == "--source" then
        return WingetComplete(params, p, COMMANDS), 1
    end

    if file_commands[sub] then
        return FindPotentialDefault(params, p)
    end

    -- A package name: slow, so only if asked for
    if PackagesEnabled() then
        return WingetComplete(params, p, PACKAGES), 1
    end
    return {}, 1
end

Completer("winget.exe", FindPotentialWinget)
