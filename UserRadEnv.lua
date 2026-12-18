local win32 = require "lrwin32"
require "Utils"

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

env = {}

env.__CPI__ = win32.GetConsoleCP
env.__CPO__ = win32.GetConsoleOutputCP

function env.__PID__()
    return win32.GetProcessId(win32.GetCurrentProcess())
end

env.__TICK__ = win32.GetTickCount

function env.__USERCD__()
    return win32.GetCurrentDirectory():gsub("^"..OrigGetEnvironmentVariable("USERPROFILE"):escape(), "~")
end

-- Git: read .git\HEAD directly instead of spawning git (this runs on every prompt)

-- Walks up from the current directory. Returns the repo root and the git dir,
-- following the "gitdir: ..." file used by worktrees and submodules.
local function FindGitDir()
    local dir = win32.GetCurrentDirectory()
    while dir do
        local gitdir = dir.."\\.git"
        local f = io.open(gitdir.."\\HEAD")
        if f then
            f:close()
            return dir, gitdir
        end
        f = io.open(gitdir)   -- .git as a file
        if f then
            local line = f:read("l") or ""
            f:close()
            local target = line:match("^gitdir:%s*(.-)%s*$")
            if target then
                target = target:gsub("/", "\\")
                if not target:match("^%a:") and not target:match("^\\\\") then
                    target = dir.."\\"..target   -- relative path
                end
                return dir, target
            end
        end
        dir = dir:match("^(.*)\\[^\\]+$")
    end
end

function env.__GITROOT__()
    local root = FindGitDir()
    return root or ""
end

function env.__GITBRANCH__()
    local _, gitdir = FindGitDir()
    if not gitdir then return "" end
    local f = io.open(gitdir.."\\HEAD")
    if not f then return "" end
    local head = f:read("l") or ""
    f:close()
    return head:match("^ref: refs/heads/(.+)") or head:sub(1, 7)   -- detached: short sha
end

-- Console size: the visible window, not the scrollback buffer

local function ConsoleInfo()
    local h = win32.GetStdHandle(win32.STD.OUTPUT_HANDLE)
    -- Support both binding styles: returns a table, or fills one passed in
    local ok, r = pcall(win32.GetConsoleScreenBufferInfo, h)
    if ok and type(r) == "table" and r.srWindow then return r end
    local csbi = {}
    ok = pcall(win32.GetConsoleScreenBufferInfo, h, csbi)
    if ok and csbi.srWindow then return csbi end
end

function env.__CONSOLEWIDTH__()
    local csbi = ConsoleInfo()
    return csbi and tostring(csbi.srWindow.Right - csbi.srWindow.Left + 1) or ""
end

function env.__CONSOLEHEIGHT__()
    local csbi = ConsoleInfo()
    return csbi and tostring(csbi.srWindow.Bottom - csbi.srWindow.Top + 1) or ""
end

function GetEnvironmentVariable(name)
    if name:beginswith('[') and name:endswith(']') then
        local o = poutput(name:sub(2, -2))
        if o == nil then return nil end
        o = o:gsub('[\r\n]+$', '')    -- drop all trailing line breaks
        o = o:gsub('\r?\n', ';')      -- CRLF or LF is one separator
        o = o:gsub('\r', ';')         -- lone CR (old Mac style)
        return o
    else
        local nameu = name:upper()
        local e = env[nameu]
        if e == nil then
            return OrigGetEnvironmentVariable(name)
        elseif type(e) == "function" then
            return e()
        else
            return e
        end
    end
end

-- Your own dynamic variables: Env\*.lua from each RadLine folder (see LoadScripts in Utils.lua),
-- e.g. %LOCALAPPDATA%\RadSoft\RadLine\Env\mine.lua containing
--   function env.__WEEK__() return os.date("%V") end
-- A UserRadEnv.lua there replaces this file: it needs a GetEnvironmentVariable(name) function,
-- and can call LoadScripts("Env") to keep the Env files.
-- A file with an error is skipped; its message is kept in UserRadEnvErrors.
UserRadEnvErrors = LoadScripts("Env")
