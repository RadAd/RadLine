-- RadLine completion tests: lua tests\run.lua [-q]   (from any directory)
--   -q  print only failures, skips and the summary, not each passing case
--
-- Loads the real RadLine scripts and lrwin32.dll and runs FindPotential, as a Tab press would,
-- against this machine: PATH, files, registry, services, processes. A throwaway git repository
-- is created in %TEMP% for the git tests. Cases for programs that aren't installed are skipped.
--
-- Each case: { params, p, has = {...}, hasnt = {...}, empty = true, once = {...}, i = n, needs = "exe" }
--   has    every one of these is in the result      hasnt  none of these is
--   once   each of these is in the result exactly once (no duplicates)
--   empty  the result is empty                      i      the returned replace position

local quiet = arg[1] == "-q"
local dir = (arg[0]:gsub("/", "\\"):match("^(.*)\\tests\\[^\\]*$")) or "."
package.cpath = dir .. "\\?.dll;" .. package.cpath
-- The same path RadLine.dll sets (SetLuaPath): a bare "?" entry before "?.lua"
package.path = dir .. "\\?;" .. dir .. "\\?.lua"

local win32 = require "lrwin32"
require "Utils"         -- for win32dir
-- Load RadLine the way RadLine.dll does (LuaRequire): require in protected mode
do
    local ok, err = pcall(require, "RadLine")
    if not ok then
        print("FAIL  loading RadLine as RadLine.dll does: " .. tostring(err))
        os.exit(1)
    end
end

-- Git fixture: branches main and feature/foo, tag v1, remote origin
local repo = (win32.GetEnvironmentVariable("TEMP") or ".") .. "\\radline-test-repo"
local function sh(cmd) return os.execute(cmd .. " > NUL 2>&1") end
sh('rmdir /s /q "' .. repo .. '"')
local have_git = sh('git init -q -b main "' .. repo .. '"')
if have_git then
    local g = 'git -C "' .. repo .. '" '
    sh(g .. "-c user.name=t -c user.email=t@t commit -q --allow-empty -m init")
    sh(g .. "branch feature/foo")
    sh(g .. "tag v1")
    sh(g .. "remote add origin https://example.invalid/x.git")
end
local C = '"' .. repo .. '"'   -- for git -C

local cases = {
    -- loader and helpers
    { name = "completion files load without errors", check = function()
        local errs = ScriptErrors.Completions
        return #errs == 0, errs[1]
    end },
    { name = "env files load without errors", check = function()
        local errs = ScriptErrors.Env
        return #errs == 0, errs[1]
    end },
    { name = "env files add the dynamic variables", check = function()
        for _, name in ipairs({ "__PID__", "__TICK__", "__CPI__", "__CPO__", "__USERCD__",
                                "__GITROOT__", "__GITREPO__", "__GITDIR__", "__GITBRANCH__", "__GITCOMMIT__", "__GITSTATE__",
                                "__GITUPSTREAM__", "__GITREMOTE__", "__GITSTASH__", "__CONSOLEWIDTH__", "__CONSOLEHEIGHT__" }) do
            if env[name] == nil then return false, name .. " missing" end
        end
        local pid = GetEnvironmentVariable("__pid__")   -- any case
        if not tostring(pid):match("^%d+$") then return false, "__PID__ is " .. tostring(pid) end
        local out = GetEnvironmentVariable("[cmd /c echo a& echo b]")
        if out ~= "a;b" then return false, "%[command]% is " .. tostring(out) end
        return true
    end },
    { name = "__USERCD__ shows the profile folder as ~", check = function()
        local cd = win32.GetCurrentDirectory()
        local saved = OrigGetEnvironmentVariable
        local function usercd(profile)
            OrigGetEnvironmentVariable = function(n) if n:upper() == "USERPROFILE" then return profile end return saved(n) end
            local ok, v = pcall(env.__USERCD__)
            OrigGetEnvironmentVariable = saved
            return ok and v or ("error: " .. tostring(v))
        end
        local parent, name = cd:match("^(.*)\\([^\\]+)$")
        local want = {
            { cd, "~" },
            { cd:upper(), "~" },                                    -- any case
            { parent, "~\\" .. name },
            { parent .. "\\", "~\\" .. name },                      -- a trailing \ on the profile
            { cd:sub(1, -2), cd },                                  -- only part of the folder name: not ~
        }
        for _, w in ipairs(want) do
            local got = usercd(w[1])
            if got ~= w[2] then return false, "USERPROFILE=" .. w[1] .. " gives " .. tostring(got) .. ", want " .. w[2] end
        end
        return true
    end },
    { name = "a user folder adds, replaces and turns off scripts", check = function()
        -- A throwaway user folder ahead of the installed one, as %LOCALAPPDATA%\RadSoft\RadLine is
        local user = (win32.GetEnvironmentVariable("TEMP") or ".") .. "\\radline-test-user"
        sh('rmdir /s /q "' .. user .. '"')
        sh('mkdir "' .. user .. '\\Completions" "' .. user .. '\\Env"')
        local function write(name, text)
            local f = assert(io.open(user .. "\\" .. name, "w")); f:write(text); f:close()
        end
        write("Completions\\zz_mine.lua", 'command_command["mine"] = { "added" }')
        write("Completions\\winget.lua", "LayerTestWinget = \"replaced\"")
        write("Completions\\rg.lua", "")
        write("Env\\mine.lua", 'env.__MINE__ = "x"')

        local saved = package.path
        package.path = user .. "\\?;" .. user .. "\\?.lua;" .. saved
        local errs, loaded = LoadScripts("Completions")
        local enverrs = LoadScripts("Env")
        package.path = saved

        local from = {}
        for _, path in ipairs(loaded) do from[path:match("[^\\]+$"):lower()] = path end
        local function in_user(name) return (from[name] or ""):lower():beginswith(user:lower()) end
        if #errs > 0 or #enverrs > 0 then return false, errs[1] or enverrs[1] end
        if not in_user("zz_mine.lua") then return false, "user file not added" end
        if not in_user("winget.lua") or LayerTestWinget ~= "replaced" then return false, "installed winget.lua not replaced" end
        if not in_user("rg.lua") then return false, "empty rg.lua didn't replace the installed one" end
        if not from["git.lua"] or in_user("git.lua") then return false, "installed git.lua not loaded" end
        if env.__MINE__ ~= "x" then return false, "Env\\mine.lua not loaded" end
        return true
    end },
    { name = "GitInfo reads the repository from its files", check = function()
        if not have_git then return true end
        local r = (win32.GetEnvironmentVariable("TEMP") or ".") .. "\\radline-test-gitenv"
        local wt = r .. "-wt"
        sh('rmdir /s /q "' .. r .. '"'); sh('rmdir /s /q "' .. wt .. '"')
        sh('git init -q -b main "' .. r .. '"')
        local g = 'git -C "' .. r .. '" -c user.name=t -c user.email=t@t '
        local function out(cmd) local h = io.popen(cmd .. " 2>NUL"); local s = h:read("a"); h:close(); return s:match("%S+") end
        sh(g .. "commit -q --allow-empty -m one")
        sh(g .. "remote add origin https://example.invalid/x.git")
        sh(g .. "config branch.main.remote origin")
        sh(g .. "config branch.main.merge refs/heads/main")
        local f = assert(io.open(r .. "\\a.txt", "w")); f:write("a"); f:close()
        sh(g .. "add a.txt"); sh(g .. "commit -q -m two")
        f = assert(io.open(r .. "\\a.txt", "w")); f:write("b"); f:close()
        sh(g .. "stash -q")
        sh('mkdir "' .. r .. '\\sub"')
        local sha = out(g .. "rev-parse --short=7 HEAD")

        local function check(info, want, label)
            if not info then return false, label .. ": no GitInfo" end
            for k, v in pairs(want) do
                if info[k] ~= v then return false, label .. ": " .. k .. " is " .. tostring(info[k]) .. ", want " .. tostring(v) end
            end
            return true
        end
        local ok, why = check(GitInfo(r .. "\\sub"), { root = r, name = "radline-test-gitenv", gitdir = r .. "\\.git",
            branch = "main", commit = sha, state = nil, upstream = "origin/main",
            remote = "https://example.invalid/x.git", stash = 1 }, "loose refs")
        if ok then
            sh(g .. "pack-refs --all")
            ok, why = check(GitInfo(r), { commit = sha }, "packed refs")
        end
        if ok then
            f = assert(io.open(r .. "\\.git\\MERGE_HEAD", "w")); f:write(sha); f:close()
            ok, why = check(GitInfo(r), { state = "MERGING" }, "merging")
            os.remove(r .. "\\.git\\MERGE_HEAD")
        end
        if ok then
            sh(g .. "checkout -q --detach")
            ok, why = check(GitInfo(r), { branch = sha, commit = sha, upstream = nil }, "detached")
            sh(g .. "checkout -q main")
        end
        if ok then
            sh(g .. 'worktree add -q -b other "' .. wt .. '"')
            local info = GitInfo(wt)
            ok, why = check(info, { root = wt, branch = "other", commit = sha, upstream = nil,
                remote = "https://example.invalid/x.git", stash = 1 }, "worktree")
            if ok and not info.gitdir:find("worktrees", 1, true) then ok, why = false, "worktree gitdir is " .. info.gitdir end
        end
        if ok and GitInfo("C:\\") ~= nil then ok, why = false, "GitInfo outside a repository" end
        sh('rmdir /s /q "' .. r .. '"'); sh('rmdir /s /q "' .. wt .. '"')
        return ok, why
    end },
    { name = "%name??default% is the default only when name is unset or empty", check = function()
        local saved = OrigGetEnvironmentVariable
        OrigGetEnvironmentVariable = function(n) return ({ SET = "value", EMPTY = "" })[n:upper()] or "" end
        local got = {
            GetEnvironmentVariable("SET??d"), GetEnvironmentVariable("UNSET??d"), GetEnvironmentVariable("EMPTY??d"),
            GetEnvironmentVariable("UNSET??"), GetEnvironmentVariable("UNSET??a b??c"),
            GetEnvironmentVariable("__PID__??d"), GetEnvironmentVariable("[cmd /c echo a??b]"),
            GetEnvironmentVariable("[cmd /c rem]??none"),
        }
        OrigGetEnvironmentVariable = saved
        local want = { "value", "d", "d", "", "a b??c", nil, "a??b", "none" }
        got[6] = tostring(got[6]):match("^%d+$") and "a number" or got[6]   -- __PID__ is a number
        want[6] = "a number"
        for k = 1, #want do
            if got[k] ~= want[k] then return false, k .. ": got " .. tostring(got[k]) .. ", want " .. tostring(want[k]) end
        end
        return true
    end },
    { name = "%{lua}% is the value of the Lua code", check = function()
        local cases = {
            { "{1 + 2}", "3" },
            { "{string.rep(\"ab\", 2)}", "abab" },
            { "{local t = {1, 2, 3} return #t}", "3" },                -- statements
            { "{luatest_n = (luatest_n or 0) + 1 return luatest_n}", "1" },
            { "{luatest_n = (luatest_n or 0) + 1 return luatest_n}", "2" },   -- kept between uses
            { "{nil}", nil }, { "{false}", nil },                       -- unset
            { "{nil}??d", "d" }, { "{\"x??y\"}??d", "x??y" },           -- default
        }
        for _, c in ipairs(cases) do
            local got = GetEnvironmentVariable(c[1])
            if got ~= c[2] then return false, c[1] .. ": got " .. tostring(got) .. ", want " .. tostring(c[2]) end
        end
        if luatest_n ~= nil then return false, "the code's globals changed RadLine's" end
        local ok, err = pcall(GetEnvironmentVariable, "{1 +}")
        if ok or not tostring(err):find("{1 +}", 1, true) then return false, "syntax error: " .. tostring(err) end
        ok, err = pcall(GetEnvironmentVariable, "{error(\"boom\")}")
        if ok or not tostring(err):find("boom", 1, true) then return false, "runtime error: " .. tostring(err) end
        return true
    end },
    { name = "%{@name}% runs the Lua code in a variable, which can contain % and :", check = function()
        local saved = OrigGetEnvironmentVariable
        local vars = {
            LUATEST_DATE = 'os.date("%Y", 0) + 0',          -- % in a pattern
            LUATEST_UPPER = '("abc"):upper()',              -- : for a method call
            LUATEST_BAD = "1 +",
        }
        OrigGetEnvironmentVariable = function(n) return vars[n:upper()] or "" end
        local results = {
            GetEnvironmentVariable("{@LUATEST_DATE}"), GetEnvironmentVariable("{ @luatest_upper }"),
            GetEnvironmentVariable("{@LUATEST_UNSET}??d"),
        }
        results[4] = GetEnvironmentVariable("{@LUATEST_UNSET}")
        local ok2, err2 = pcall(GetEnvironmentVariable, "{@LUATEST_BAD}")
        OrigGetEnvironmentVariable = saved
        local year = os.date("%Y", 0)
        if results[1] ~= year and results[1] ~= tostring(year - 1) then return false, "date: " .. tostring(results[1]) end
        if results[2] ~= "ABC" then return false, "upper: " .. tostring(results[2]) end
        if results[4] ~= nil then return false, "unset: " .. tostring(results[4]) end
        if results[3] ~= "d" then return false, "unset with a default: " .. tostring(results[3]) end
        if ok2 or not tostring(err2):find("%{@LUATEST_BAD}%:1:", 1, true) then return false, "error: " .. tostring(err2) end
        return true
    end },
    { name = "a user file can replace FindPotential and GetEnvironmentVariable", check = function()
        -- From the first call: RadLine.dll uses a new Lua state for every Tab, so run another lua
        local user = (win32.GetEnvironmentVariable("TEMP") or ".") .. "\\radline-test-override"
        sh('rmdir /s /q "' .. user .. '"')
        sh('mkdir "' .. user .. '\\Completions" "' .. user .. '\\Env"')
        local function write(name, text)
            local f = assert(io.open(user .. "\\" .. name, "w")); f:write(text); f:close()
        end
        write("Completions\\zz_wrap.lua", [[
local installed = FindPotential
function FindPotential(params, p)
    local r, i = installed(params, p)
    table.insert(r, 1, "FROM-USER")
    return r, i
end]])
        write("Env\\zz_wrap.lua", [[
local installed = GetEnvironmentVariable
function GetEnvironmentVariable(name)
    if name:upper() == "RADLINE_TEST" then return "from user" end
    return installed(name)
end]])
        write("check.lua", string.format([[
package.cpath = %q .. "\\?.dll;" .. package.cpath
package.path = %q
require "RadLine"
io.write(tostring(FindPotential({ "echo", "x" }, 2)[1]), " ", tostring(GetEnvironmentVariable("RADLINE_TEST")))]],
            dir, user .. "\\?;" .. user .. "\\?.lua;" .. package.path))
        local lua = arg[-1] or "lua"
        local h = io.popen('""' .. lua .. '" "' .. user .. '\\check.lua" 2>&1"')   -- cmd /c drops the outer quotes
        local out = h:read("a"); h:close()
        return out == "FROM-USER from user", "got " .. out
    end },
    { name = "MatchPrefix ignores case and quotes", check = function()
        local r = MatchPrefix({ '"Apache Conf"', "apple", "Banana" }, '"AP')
        return #r == 2 and r[1] == '"Apache Conf"' and r[2] == "apple", "got " .. #r
    end },
    { name = "CachedCmdOutput reuses output until it expires", check = function()
        local cmd = "echo %TIME%"                                    -- changes every 10 ms
        local key = tostring(os.time()) .. tostring(os.clock())     -- a fresh cache entry
        local a = CachedCmdOutput(cmd, 60, key)[1]
        local b = CachedCmdOutput(cmd, 60, key)[1]
        -- A fast machine runs all three in the same 10 ms, when %TIME% is the same: wait for it to change
        local t0 = win32.GetTickCount()
        while win32.GetTickCount() - t0 < 30 do end
        local c = CachedCmdOutput(cmd, 0, key)[1]                   -- expired: runs again
        return a == b and a ~= c, "first " .. tostring(a) .. ", cached " .. tostring(b) .. ", expired " .. tostring(c)
    end },

    -- first word: programs, no duplicates
    { {"notepad"}, 1, once = {"notepad.exe"} },
    { {"notepad.e"}, 1, has = {"notepad.exe"} },
    { {"dir", "&", "notepa"}, 3, has = {"notepad.exe"} },

    -- files, folders, environment variables
    { {"cd", "C:\\Win"}, 2, has = {"Windows\\"}, hasnt = {"win.ini"}, i = 4 },
    -- an environment variable replaces from its %, also after a folder and in quotes
    { {"echo", "%TE"}, 2, has = {"%TEMP%"}, i = 1 },
    { {"dir", "C:\\foo\\%TE"}, 2, has = {"%TEMP%"}, i = 8 },
    { {"dir", '"C:\\foo\\%TE'}, 2, has = {"%TEMP%"}, i = 9 },
    { {"type", dir .. "\\RadLine.l"}, 2, has = {"RadLine.lua"} },
    { {"echo", "%USERP"}, 2, has = {"%USERPROFILE%"} },
    { {"echo", "%__TI"}, 2, once = {"%__TICK__%"} },
    { {"echo", "%__"}, 2, has = {"%__PID__%", "%__USERCD__%", "%__CPI__%", "%__GITBRANCH__%", "%__CONSOLEWIDTH__%", "%__APPDIR__%"} },
    { {"set", "PAT"}, 2, has = {"PATH", "PATHEXT"} },

    -- command names: case, extension, quoted path, after & and |
    { {"GIT.EXE", "sta"}, 2, has = {"status"}, needs = "git" },
    { {'"C:\\Program Files\\Git\\cmd\\git.exe"', "sta"}, 2, has = {"status"}, needs = "git" },
    { {"dir", "&", "git", "sta"}, 4, has = {"status"}, needs = "git" },

    -- where, reg
    { {"where", "/"}, 2, has = {"/r", "/q"} },
    { {"where", "/r", "C:\\Win"}, 3, has = {"Windows\\"} },
    { {"reg", "qu"}, 2, has = {"query"} },
    { {"reg", "query", "HKCU\\Soft"}, 3, has = {"Software\\"}, i = 6 },
    { {"reg", "query", "HKXX\\Soft"}, 3, empty = true },
    { {"reg", "query", "HKCU\\Software", "/"}, 4, has = {"/v", "/s", "/reg:64"} },
    { {"reg", "add", "HKCU\\x", "/t", "REG_D"}, 5, has = {"REG_DWORD"} },
    { {"reg", "copy", "HKCU\\x", "HKCU\\Soft"}, 4, has = {"Software\\"} },
    { {"reg", "export", "HKCU\\x", dir .. "\\RadLine.l"}, 4, has = {"RadLine.lua"} },
    { {"reg", "flags", "HKLM\\x", "Q"}, 4, has = {"QUERY"} },

    -- wrappers
    { {"start", "/m"}, 2, has = {"/min", "/max"} },
    { {"start", '"title"', "/wait", "notepa"}, 4, has = {"notepad.exe"} },
    { {"start", "/d", "C:\\Win"}, 3, has = {"Windows\\"} },
    { {"gsudo", "-n", "notepa"}, 3, has = {"notepad.exe"} },
    { {"gsudo", "git", "-C", C, "checkout", "fea"}, 6, has = {"feature/foo"}, needs = "git" },

    -- git (in the fixture repository, through git -C)
    { {"git", "sw"}, 2, has = {"switch"}, needs = "git" },
    { {"git", "-"}, 2, has = {"-C", "--no-pager"}, needs = "git" },
    { {"git", "-C", C, "checkout", "fea"}, 5, has = {"feature/foo"}, i = 1, needs = "git" },
    { {"git", "-C", C, "log", "v"}, 5, has = {"v1"}, needs = "git" },
    { {"git", "-C", C, "push", ""}, 5, has = {"origin"}, needs = "git" },
    { {"git", "-C", C, "push", "origin", "ma"}, 6, has = {"main"}, needs = "git" },
    { {"git", "-C", C, "checkout", "--d"}, 5, has = {"--detach"}, hasnt = {"--no-detach"}, needs = "git" },
    { {"git", "-C", C, "checkout", "--no-d"}, 5, has = {"--no-detach"}, needs = "git" },
    { {"git", "-C", C, "stash", "p"}, 5, has = {"pop", "push"}, needs = "git" },
    { {"git", "-C", C, "remote", "remove", "o"}, 6, has = {"origin"}, needs = "git" },
    { {"git", "-C", C, "commit", "-m", "x"}, 6, empty = true, needs = "git" },
    { {"git", "help", "reb"}, 3, has = {"rebase"}, needs = "git" },
    -- RadLine splits "a=b" into "a", "=", "b"
    { {"git", "-c", "core.x", "=", "1", "-C", C, "checkout", "fea"}, 9, has = {"feature/foo"}, needs = "git" },
    { {"git", "--git-dir", "=", '"' .. repo .. '\\.git"', "sw"}, 5, has = {"switch"}, needs = "git" },
    { {"git", "--git-dir", "=", "C:\\Win"}, 4, has = {"Windows\\"}, needs = "git" },

    -- winget
    { {"winget", "up"}, 2, has = {"upgrade", "update"}, needs = "winget" },
    { {"winget", "install", "--s"}, 3, has = {"--source", "--scope"}, needs = "winget" },
    { {"winget", "install", "--scope", "m"}, 4, has = {"machine"}, needs = "winget" },
    { {"winget", "install", "--id", ""}, 4, empty = true, needs = "winget" },
    { {"winget", "hash", dir .. "\\RadLine.l"}, 3, has = {"RadLine.lua"}, needs = "winget" },

    -- bat, less, rg
    { {"bat", "--th"}, 2, has = {"--theme"}, hasnt = {"--theme <theme>"}, needs = "bat" },
    { {"bat", "--pl"}, 2, has = {"--plain"}, hasnt = {"--plain..."}, needs = "bat" },
    { {"bat", "-l", "Apa"}, 3, has = {'"Apache Conf"'}, needs = "bat" },
    { {"bat", "--paging", "n"}, 3, has = {"never"}, needs = "bat" },
    { {"less", "--buf"}, 2, has = {"--buffers="}, hasnt = {"--buffers=[N]"} },
    { {"rg", "-t", "py"}, 3, has = {"py"}, needs = "rg" },
    { {"rg", "--sor"}, 2, has = {"--sort="}, needs = "rg" },

    -- taskkill, sc, net, wsl
    { {"taskkill", "/IM", "svch"}, 3, once = {"svchost.exe"} },
    { {"taskkill", "/f", "x"}, 3, empty = true },
    { {"sc", "qu"}, 2, has = {"query", "queryex"} },
    { {"sc", "stop", "Winm"}, 3, has = {"Winmgmt"} },
    { {"sc", "start", "Winm"}, 3, hasnt = {"Winmgmt"} },
    { {"sc", "config", "x", "start=", "d"}, 5, has = {"demand", "disabled"} },
    { {"sc", "config", "x", "start", "=", "d"}, 6, has = {"demand", "disabled"} },   -- as RadLine splits it
    { {"sc", "query", "state", "=", ""}, 5, has = {"active", "inactive", "all"} },
    { {"net", "stop", "Winm"}, 3, has = {"Winmgmt"} },
    { {"wsl", "--shell-type", "l"}, 3, has = {"login"} },
}

local function installed(exe)
    return #FindPathExeFiles(exe .. ".") > 0
end

-- Windows names (variables, registry keys, files) ignore case, and differ in case between machines:
-- the runner has Path and HKCU\SOFTWARE where another machine has PATH and HKCU\Software
local function contains(list, v)
    local n = 0
    v = v:lower()
    for _, x in ipairs(list) do if x:lower() == v then n = n + 1 end end
    return n
end

local pass, fail, skip = 0, 0, 0
for _, c in ipairs(cases) do
    local label, ok, why
    if c.check then
        label = c.name
        ok, why = c.check()
    elseif c.needs and (not installed(c.needs) or (c.needs == "git" and not have_git)) then
        skip = skip + 1
        print("SKIP  " .. table.concat(c[1], " ") .. "   (" .. c.needs .. " not installed)")
        goto continue
    else
        label = table.concat(c[1], " ")
        local t0 = os.clock()
        local done, r, i = pcall(FindPotential, c[1], c[2])
        label = string.format("%-45s %5.0f ms", label, (os.clock() - t0) * 1000)
        ok = done
        if not done then
            why = "error: " .. tostring(r)
        else
            r = r or {}
            for _, v in ipairs(c.has or {}) do
                if contains(r, v) == 0 then ok = false; why = "missing " .. v end
            end
            for _, v in ipairs(c.once or {}) do
                if contains(r, v) ~= 1 then ok = false; why = v .. " found " .. contains(r, v) .. " times" end
            end
            for _, v in ipairs(c.hasnt or {}) do
                if contains(r, v) > 0 then ok = false; why = "unexpected " .. v end
            end
            if c.empty and #r > 0 then ok = false; why = "expected nothing, got " .. r[1] .. " (+" .. (#r - 1) .. ")" end
            if c.i and (i or 1) ~= c.i then ok = false; why = "i = " .. tostring(i) .. ", expected " .. c.i end
        end
    end
    if ok then pass = pass + 1 else fail = fail + 1 end
    if not (ok and quiet) then
        print((ok and "ok    " or "FAIL  ") .. label .. (ok and "" or ("   " .. tostring(why))))
    end
    ::continue::
end

sh('rmdir /s /q "' .. repo .. '"')
print(string.format("\n%d passed, %d failed, %d skipped", pass, fail, skip))
os.exit(fail == 0 and 0 or 1)
