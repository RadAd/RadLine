-- RadLine scripting. RadLine.dll requires this file and calls:
--   FindPotential(params, p)       on every Tab press, in a new Lua state each time
--   GetEnvironmentVariable(name)   for every environment variable cmd reads, in one Lua state
--                                  kept for the life of cmd
-- The completions are added by Completions\*.lua and the dynamic environment variables by
-- Env\*.lua, from each RadLine folder (see LoadScripts in Utils.lua). A RadLine.lua in a folder
-- earlier in the list replaces this file.
--
-- A completer is function(params, p) -> list, i
--   params  the words of the command line, p the one being completed
--   list    the completions
--   i       where in params[p] the completion replaces from (1 = the whole word, GetParam's i =
--           the part after the last "\"). Always return it.
--
-- Sections: helpers, data sources (files, programs, environment, registry, command output),
-- completers, building blocks for user completers, command tables, FindPotential.

local win32 = require "lrwin32"
require "Utils"

function DebugOutLn(s)
    win32.OutputDebugString(s .. "\n")
end

DebugOutLn("RadLine " .. _VERSION)


-- Dynamic environment variables -------------------------------------------------------------------

-- Runs a command and returns its output, or nil when it can't be run
function poutput(cmd)
    local openPop = io.popen(cmd, 'r')
    if openPop == nil then
        print("Error popen: "..cmd)
        return nil
    end
    local output = openPop:read('*all')
    openPop:close()
    return output
end

-- The dynamic environment variables: a name in upper case, and a value or a function that returns it.
-- Env\*.lua add them, for example: function env.__WEEK__() return os.date("%V") end
env = {}

-- Splits "name??default" into name and default, or returns nil when there is no default.
-- In %[command]??default% only a ?? after the command counts, so the command can contain ??.
local function SplitDefault(name)
    local n, default
    if name:beginswith('[') then
        n, default = name:match("^(%b[])%?%?(.*)$")
    elseif name:beginswith('{') then
        n, default = name:match("^(%b{})%?%?(.*)$")
    else
        n, default = name:match("^(.-)%?%?(.*)$")
    end
    if n ~= nil and n ~= "" then
        return n, default
    end
end

-- The globals of %{lua}% code. Reads fall through to RadLine's globals, and what the code sets is
-- kept here, so it lasts from one use to the next without changing anything RadLine uses.
local lua_globals = setmetatable({}, { __index = _G })

-- Runs the Lua code of %{lua}%: an expression, or statements that return the value.
-- Returns the value as a string, or nil (unset) when it is nil or false.
local function RunLua(code, label)
    local chunkname = "=" .. (label or "%{" .. code .. "}%")    -- errors start with it, eg %{1 +}%:1: ...
    local f, err = load("return " .. code, chunkname, "t", lua_globals)
    if f == nil then
        -- Not an expression: statements. When neither, report it as an expression, the usual case
        f = load(code, chunkname, "t", lua_globals)
    end
    if f == nil then
        error(err, 0)
    end
    local v = f()
    if v == nil or v == false then
        return nil
    end
    return tostring(v)
end

-- Called by RadLine.dll for every environment variable cmd reads:
--   %name??default%  the value of name, or default when that is unset or empty
--   %[command]%      the output of the command, its lines joined by ;
--   %{lua}%          the value of the Lua code
--   %{@name}%        the value of the Lua code in the environment variable name
--   a name in env    its value
--   anything else    the real environment variable
function GetEnvironmentVariable(name)
    local n, default = SplitDefault(name)
    if n ~= nil then
        -- The global, so a replacement GetEnvironmentVariable is used for name too
        local v = GetEnvironmentVariable(n)
        if v == nil or v == "" then
            return default
        end
        return v
    elseif name:beginswith('[') and name:endswith(']') then
        local o = poutput(name:sub(2, -2))
        if o == nil then return nil end
        o = o:gsub('[\r\n]+$', '')    -- drop all trailing line breaks
        o = o:gsub('\r?\n', ';')      -- CRLF or LF is one separator
        o = o:gsub('\r', ';')         -- lone CR (old Mac style)
        return o
    elseif name:beginswith('{') and name:endswith('}') then
        local code = name:sub(2, -2)
        -- %{@NAME}%: the code is in the environment variable NAME, where it can contain % and :
        local var = code:match("^%s*@(%S+)%s*$")
        if var ~= nil then
            code = OrigGetEnvironmentVariable(var)
            if code == nil or code == "" then
                return nil      -- unset, like %NAME% when NAME is unset (so a ??default works)
            end
        end
        return RunLua(code, var and "%{@" .. var .. "}%")
    else
        local e = env[name:upper()]
        if e == nil then
            return OrigGetEnvironmentVariable(name)
        elseif type(e) == "function" then
            return e()
        else
            return e
        end
    end
end

-- Helpers ---------------------------------------------------------------------------------------

function CaseInsensitiveLess(s1, s2)
    return s1:lower() < s2:lower()
end

-- The entries of list starting with s, ignoring case and quotes ("Apa" finds "Apache Conf" in quotes)
function MatchPrefix(list, s)
    local f, low = {}, (s or ""):gsub('"', ''):lower()
    for _, c in ipairs(list or {}) do
        if c:gsub('"', ''):lower():beginswith(low) then f[#f+1] = c end
    end
    return f
end

-- Remove case-insensitive duplicates, keeping the first (so the original order is kept)
function Unique(t)
    local seen, r = {}, {}
    for _, v in ipairs(t) do
        local k = v:lower()
        if not seen[k] then
            seen[k] = true
            r[#r+1] = v
        end
    end
    return r
end

-- Data sources ----------------------------------------------------------------------------------

-- cmd.exe's own commands
internal = {
    "assoc", "call", "cd", "chdir", "cls", "color", "copy", "date", "del", "dir", "echo", "endlocal", "erase", "exit", "for",
    "ftype", "goto", "if", "md", "mkdir", "mklink", "move", "path", "popd", "prompt", "pushd", "rem", "ren", "rd", "rmdir",
    "set", "setlocal", "shift", "start", "time", "title", "type", "ver", "verify", "vol"
}

-- Variables cmd.exe provides that aren't in the environment block.
-- The dynamic variables from Env\*.lua (%__TICK__% etc.) are added by OtherEnv().
other_env = {
    "%CD%", "%CMDCMDLINE%", "%CMDEXTVERSION%", "%DATE%", "%ERRORLEVEL%", "%RANDOM%", "%TIME%",
    "%FIRMWARE_TYPE%", "%HighestNumaNodeNumber%",
    "%__APPDIR__%", "%__CD__%", "%RADLINE_LOADED%", "%RADLINE_DIR%",
    "%=ExitCode%", "%=ExitCodeAscii%", "%=C:%", "%=D:%", "%=E:%", "%=F:%"
}

-- other_env plus the names in the env table, so new entries there complete
-- without being listed twice.
local function OtherEnv()
    local r = {}
    table.append(r, other_env)
    local names = {}
    for k in pairs(env) do names[#names+1] = "%" .. k .. "%" end
    table.sort(names, CaseInsensitiveLess)      -- pairs() order is random
    table.append(r, names)
    return r
end

local function FileNameIsDir(s)
    return s:sub(-1) == "\\"
end

-- Folders first, then case-insensitive
local function FileNameLess(s1, s2)
    local d1, d2 = FileNameIsDir(s1), FileNameIsDir(s2)
    if d1 ~= d2 then return d1 end
    return CaseInsensitiveLess(s1, s2)
end

-- Files matching a wildcard pattern; folders end in "\". Expands %VAR% and, with RADLINE_TILDE=1, ~\
FindFilesE = { All = 0, DirOnly = 1, FileOnly = 2 }
function FindFiles(s, e)
    assert(table.contains(FindFilesE, e), "e=" .. tostring(e) .. " is not in FindFilesE")
    s = s:gsub('"', '')

    if s:beginswith("~\\") and tonumber(win32.GetEnvironmentVariable("RADLINE_TILDE") or 0) ~= 0 then
        s = "%USERPROFILE%" .. s:sub(2, -1)
    end

    -- %CD% is cmd's own, which ExpandEnvironmentStrings doesn't know: set it for the expansion, unless there
    -- is a CD variable already, which cmd uses instead too (and must be kept)
    local setcd = win32.GetEnvironmentVariable("CD") == nil
    if setcd then win32.SetEnvironmentVariable("CD", win32.GetCurrentDirectory()) end
    s = win32.ExpandEnvironmentStrings(s)
    if setcd then win32.SetEnvironmentVariable("CD", nil) end

    local files = {}
    for name, data in win32dir(s) do
        local isdir = (data.dwFileAttributes & win32.FILE_ATTRIBUTE.DIRECTORY) ~= 0
        if (e == FindFilesE.All) or (e == FindFilesE.DirOnly) == isdir then
            files[#files+1] = isdir and (name .. "\\") or name
        end
    end

    table.sort(files, FileNameLess)
    return files
end

-- Set of executable extensions from PATHEXT, upper case with the dot: { [".EXE"] = true, ... }
local function GetPathExtSet()
    local set = {}
    for _, e in ipairs((win32.GetEnvironmentVariable("PATHEXT") or ".COM;.EXE;.BAT;.CMD"):split(";")) do
        set[e:upper()] = true
    end
    return set
end

-- Executables starting with s: one directory search, filtered by PATHEXT
-- (rather than one search per PATHEXT extension)
function FindExeFiles(s, pathext)
    pathext = pathext or GetPathExtSet()
    local f = {}
    for _, name in ipairs(FindFiles(s .. "*", FindFilesE.FileOnly)) do
        local ext = name:match("^.+(%.[^.]+)$")
        if ext and pathext[ext:upper()] then
            f[#f+1] = name
        end
    end
    return f
end

-- Executables starting with s in every PATH folder
function FindPathExeFiles(s)
    local pathext = GetPathExtSet()
    local f = {}
    for _, dir in ipairs((win32.GetEnvironmentVariable("PATH") or ""):split(";")) do
        dir = dir:gsub('"', ''):gsub("\\+$", "")
        if dir ~= "" then   -- an empty entry would search the root of the current drive
            table.append(f, FindExeFiles(dir .. "\\" .. s, pathext))
        end
    end
    return f
end

-- Environment variable names starting with s, sorted; enclose wraps them in %...%
function FindEnv(s, enclose)
    s = s:upper()
    local e = {}
    for k in pairs(win32.GetEnvironmentStrings()) do
        if k:upper():beginswith(s) then
            e[#e+1] = enclose and ("%" .. k .. "%") or k
        end
    end
    table.sort(e, CaseInsensitiveLess)  -- pairs() order is random
    return e
end

-- Where an unclosed %VAR starts in s (an odd number of %), or nil
local function FindEnvBegin(s)
    local _, count = s:gsub("%%", "")
    if count % 2 == 1 then
        return s:match("^.*()%%")       -- the last %
    end
    return nil
end

-- doskey aliases starting with s
function FindAlias(s)
    s = s:lower()
    local a = {}
    for k in pairs(win32.GetConsoleAliases("cmd.exe") or {}) do
        if k:lower():beginswith(s) then
            a[#a+1] = k
        end
    end
    return a
end

local reg_root_keys = {
    HKCU = win32.HKEY.CURRENT_USER,
    HKCR = win32.HKEY.CLASSES_ROOT,
    HKLM = win32.HKEY.LOCAL_MACHINE,
    HKCC = win32.HKEY.CURRENT_CONFIG,
    HKU = win32.HKEY.USERS,
    HKEY_CURRENT_USER = win32.HKEY.CURRENT_USER,
    HKEY_CLASSES_ROOT = win32.HKEY.CLASSES_ROOT,
    HKEY_LOCAL_MACHINE = win32.HKEY.LOCAL_MACHINE,
    HKEY_CURRENT_CONFIG = win32.HKEY.CURRENT_CONFIG,
    HKEY_USERS = win32.HKEY.USERS,
}

-- The names of an open key's subkeys
local function RegSubkeys(k)
    local l = {}
    local i = 0
    local n = win32.RegEnumKeyEx(k, i)
    while n do
        l[#l+1] = n
        i = i + 1
        n = win32.RegEnumKeyEx(k, i)
    end
    return l
end

-- Registry keys completing s: "HKCU\Soft" -> { "Software\" }, "HK" -> root keys
function FindRegKey(s)
    local r = {}
    local last = s:match("^.*()\\")    -- the last \
    if not last then
        local p = s:upper()
        for k in pairs(reg_root_keys) do
            if k:beginswith(p) then r[#r+1] = k .. "\\" end
        end
        return r
    end

    local parent, p = s:sub(1, last - 1), s:sub(last + 1):lower()
    local k
    local first = parent:find("\\", 1, true)
    if first then
        local root = reg_root_keys[parent:sub(1, first - 1):upper()]
        k = root and win32.RegOpenKey(root, parent:sub(first + 1))
    else
        k = reg_root_keys[parent:upper()]
    end

    if k then
        for _, v in ipairs(RegSubkeys(k)) do
            if v:lower():beginswith(p) then r[#r+1] = v .. "\\" end
        end
        win32.RegCloseKey(k)
    end
    return r
end

-- The lines a command prints (run by cmd.exe)
function GetCmdOutput(cmd)
    local d = {}
    if not cmd then return d end
    local f1 = io.popen(cmd, 'r')
    if not f1 then return d end
    for line in f1:lines() do
        d[#d+1] = line
    end
    f1:close()
    return d
end

-- 32-bit FNV-1a hash of a string, as 8 hex digits
local function Hash(s)
    local h = 0x811c9dc5
    for j = 1, #s do
        h = ((h ~ s:byte(j)) * 0x01000193) & 0xffffffff
    end
    return string.format("%08x", h)
end

-- GetCmdOutput, remembered in %TEMP% for the given number of seconds. Each Tab press starts a
-- new Lua state, so this is the only way to reuse slow output between presses.
--   key_extra: anything else the output depends on, e.g. the current directory
-- Empty output (often a failure) isn't stored.
function CachedCmdOutput(cmd, seconds, key_extra)
    local key = cmd .. "|" .. (key_extra or "")
    local path = (win32.GetEnvironmentVariable("TEMP") or ".") .. "\\RadLine-cache-" .. Hash(key) .. ".txt"

    local f = io.open(path, "rb")
    if f then
        local t = tonumber(f:read("l") or "")
        if t and os.time() - t < seconds and f:read("l") == key then
            local d = {}
            for line in f:lines() do d[#d+1] = line end
            f:close()
            return d
        end
        f:close()
    end

    local d = GetCmdOutput(cmd)
    if #d > 0 then
        f = io.open(path, "wb")
        if f then
            f:write(os.time(), "\n", key, "\n", table.concat(d, "\n"), "\n")
            f:close()
        end
    end
    return d
end

-- Completers ------------------------------------------------------------------------------------

-- The word being completed without quotes, and where its last path part starts
function GetParam(params, p)
    local s = params[p] or ""
    local i = s:match'^.*()[\\/]' -- Find last of '\' or '/'
    i = i and i + 1 or 1
    if #s > 0 and s:sub(1, 1) == '"' then
        s = s:sub(2)
        if i == 1 then
            i = i + 1
        end
    end
    if #s > 0 and s:sub(#s, #s) == '"' then
        s = s:sub(1, -2)
    end
    return s, i
end

-- The word before params[p]. RadLine splits "a=b" into the words "a", "=", "b",
-- so after "a=" (sc's "state= ", --name=) it is "a=".
function PrevParam(params, p)
    local prev = params[p - 1] or ""
    if prev == "=" then return (params[p - 2] or "") .. "=" end
    return prev
end

function FindPotentialDefault(params, p)
    local s, i = GetParam(params, p)
    return FindFiles(s .. "*", FindFilesE.All), i
end

function FindPotentialExe(params, p)    -- checks path, no alias
    local s, i = GetParam(params, p)
    local f = MatchPrefix(internal, s)
    table.append(f, FindFiles(s .. "*", FindFilesE.DirOnly))
    table.append(f, FindExeFiles(s))
    table.append(f, FindPathExeFiles(s))
    return Unique(f), i
end

function FindPotentialDirs(params, p)
    local s, i = GetParam(params, p)
    return FindFiles(s .. "*", FindFilesE.DirOnly), i
end

function FindPotentialDlls(params, p)
    local s, i = GetParam(params, p)
    return FindFiles(s .. "*.dll", FindFilesE.FileOnly), i
end

function FindPotentialAlias(params, p)
    local s = GetParam(params, p)
    return FindAlias(s), 1
end

function FindPotentialEnv(params, p)
    local s = GetParam(params, p)
    return FindEnv(s, false), 1
end

-- Lines of the command in command_output[program], e.g. names a batch file prints
function FindPotentialCmdOutput(params, p)
    local s = GetParam(params, p)
    return MatchPrefix(GetCmdOutput(command_output[params[1]]), s), 1
end

-- Building blocks for user completers ------------------------------------------------------------

-- Option names copied from --help text, without their placeholders:
--   "--theme <theme>" -> "--theme", "--buffers=[N]" -> "--buffers=", "--plain..." -> "--plain"
function CleanOptions(list)
    local r = {}
    for _, o in ipairs(list) do
        o = o:gsub("%s.*$", ""):gsub("=.*$", "="):gsub("%.%.%.$", "")
        r[#r+1] = o
    end
    return r
end

local function Resolve(v, params, p)
    if type(v) == "function" then return v(params, p) end
    return v
end

-- Completion for a program's options and their values.
--   options:  list of options, or function(params, p) returning one
--   values:   { [option] = list, or function(params, p) returning one } for the word after
--             that option. "/" options match in any case (/IM = /im), "-" options exactly.
--   fallback: completer for any other word (default: file names)
function OptionCompleter(options, values, fallback)
    values = values or {}
    fallback = fallback or FindPotentialDefault
    return function(params, p)
        local s = GetParam(params, p)
        local prev = PrevParam(params, p)
        local v = values[prev]
        if v == nil and prev:sub(1, 1) == "/" then v = values[prev:lower()] end
        if p > 1 and v ~= nil then
            return MatchPrefix(Resolve(v, params, p), s), 1
        end
        local c = s:sub(1, 1)
        if c == "-" or c == "/" then
            return MatchPrefix(Resolve(options, params, p), s), 1
        end
        return fallback(params, p)
    end
end

-- Completion for a program that runs another command: gsudo, start, ...
-- The command and everything after it complete as if it had been typed on its own,
-- e.g. "gsudo git checkout ma".
--   options:       the wrapper's own options (before the command)
--   value_options: { [option] = true } for options followed by a value (start /d dir)
--   title:         a quoted first word is a window title, not the command (start "x" prog)
function WrapperCompleter(options, value_options, title)
    value_options = value_options or {}
    return function(params, p)
        local k = 2
        while k < p do
            local w = params[k] or ""
            local c = w:sub(1, 1)
            if title and k == 2 and c == '"' then
                k = k + 1
            elseif c == "/" or c == "-" then
                k = k + (value_options[w:lower()] and 2 or 1)
            else
                break
            end
        end
        if p < k then                                -- the value of one of the wrapper's options
            return FindPotentialDefault(params, p)
        end
        if p == k then
            local s = GetParam(params, p)
            local c = s:sub(1, 1)
            if c == "/" or c == "-" then
                return MatchPrefix(options, s), 1
            end
            return FindPotentialExe(params, p)
        end
        local sub = {}
        for j = k, #params do sub[#sub+1] = params[j] end
        return FindPotential(sub, p - k + 1)
    end
end

-- Command tables --------------------------------------------------------------------------------

-- The name a command table is keyed by: no quotes, no directory, lower case.
-- "C:\Program Files\Git\cmd\git.exe" -> git.exe
local function CommandName(s)
    s = (s or ""):gsub('"', '')
    return (s:match("[^\\/]*$") or s):lower()
end

-- Command tables are case-insensitive, and "git" finds an entry for "git.exe"
-- (and "git.exe" an entry for "git"), trying the extensions in PATHEXT order.
local function LookUpExt(t, key)
    if type(key) ~= "string" then return nil end
    key = CommandName(key)
    local f = rawget(t, key)
    if f ~= nil then return f end
    for _, ext in ipairs((win32.GetEnvironmentVariable("PATHEXT") or ""):split(";")) do
        f = rawget(t, key .. ext:lower())
        if f ~= nil then return f end
    end
    local base = key:match("^(.+)%.[^.]+$")
    if base then
        f = rawget(t, base)
        if f ~= nil then return f end
    end
    return rawget(t, "_default")
end

local function SetLower(t, key, value)
    rawset(t, type(key) == "string" and key:lower() or key, value)
end

local function CommandTable(t)
    local lower = {}
    for k, v in pairs(t) do SetLower(lower, k, v) end
    return setmetatable(lower, { __index = LookUpExt, __newindex = SetLower })
end

-- A completer for everything after the program name: see Completer()
command_completer = CommandTable({})

-- Or, for simple cases, data by position:
command_command = CommandTable({})  -- the first argument: list or completer
command_options = CommandTable({})  -- words starting with / or -: list or completer
command_fn = CommandTable({         -- anything else: completer
    _default = FindPotentialDefault,
    cd = FindPotentialDirs,
    chdir = FindPotentialDirs,
    md = FindPotentialDirs,
    mkdir = FindPotentialDirs,
    pushd = FindPotentialDirs,
})
command_output = CommandTable({})   -- for FindPotentialCmdOutput: the command to run

-- Use fn for every argument of the program
function Completer(name, fn)
    command_completer[name] = fn
end

-- FindPotential ---------------------------------------------------------------------------------

command_sep = {
    ["&"] = true;
    ["|"] = true;
    ["&&"] = true;
    ["||"] = true;
}

redirect_sep = {
    [">"] = true;
    [">>"] = true;
    ["<"] = true;
    ["2>"] = true;
}

-- The command the parameter at p belongs to starts after the last "&", "|", "&&" or "||".
-- Returns that command's own params (so params[1] is the command) and p relative to them.
local function CurrentCommand(params, p)
    local first = 1
    for j = p - 1, 1, -1 do
        if command_sep[params[j]] then
            first = j + 1
            break
        end
    end
    if first == 1 then return params, p end
    local sub = {}
    for j = first, #params do sub[#sub+1] = params[j] end
    return sub, p - first + 1
end

-- A list or a completer from a command table
local function Apply(v, params, p, s)
    if type(v) == "function" then return v(params, p) end
    return MatchPrefix(v, s), 1
end

-- Called by RadLine.dll: the completions for params[p], and where in it they replace from
function FindPotential(params, p)
    params, p = CurrentCommand(params, p)
    local s, i = GetParam(params, p)
    local e = FindEnvBegin(s)

    if e then
        local f = FindEnv(s:sub(e + 1), true)
        table.append(f, Unique(MatchPrefix(OtherEnv(), s:sub(e))))
        -- e is where the % is in s, the word without its opening quote: count that quote back in
        local raw = params[p] or ""
        return f, e + (raw:sub(1, 1) == '"' and 1 or 0)
    elseif p == 1 then
        local f = {}
        if i == 1 then
            table.append(f, MatchPrefix(internal, s))
            table.append(f, FindFiles(s .. "*", FindFilesE.DirOnly))
            table.append(f, FindExeFiles(s))
            table.append(f, FindPathExeFiles(s))
            table.append(f, FindAlias(s))
        else
            table.append(f, FindFiles(s .. "*", FindFilesE.DirOnly))
            table.append(f, FindExeFiles(s))
        end
        return Unique(f), i
    elseif redirect_sep[params[p - 1]] then
        return FindFiles(s .. "*", FindFilesE.All), i
    end

    local command = params[1]
    local completer = command_completer[command]
    if completer then
        return completer(params, p)
    end
    local c = s:sub(1, 1)
    if c == "/" or c == "-" then
        return Apply(command_options[command], params, p, s)
    end
    local first = command_command[command]
    if p == 2 and first then
        return Apply(first, params, p, s)
    end
    return command_fn[command](params, p)
end

-- Script folders ----------------------------------------------------------------------------------

-- Completions\*.lua and Env\*.lua from each RadLine folder (see LoadScripts in Utils.lua).
-- Loaded last, so they can change anything above, even replace FindPotential or GetEnvironmentVariable.
-- A file with an error is skipped; its message is kept in ScriptErrors.Completions or ScriptErrors.Env.
ScriptErrors = {
    Completions = LoadScripts("Completions"),
    Env = LoadScripts("Env"),
}
