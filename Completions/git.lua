-- git: asks git itself, using the same hooks as git's bash completion
--   commands and aliases:      git --list-cmds=...
--   options of a command:      git <command> --git-completion-helper
--   subcommands (stash, remote, worktree...): the same helper's words without a dash
-- plus branches/tags, remotes and stashes for the commands that take them.
-- Each git call is about 0.1 s.

-- Global options taking a separate value: git -C <dir> status
local global_with_value = { ["-C"] = true, ["-c"] = true }

local global_options = {
    "-C", "-c", "-p", "-P", "--paginate", "--no-pager", "--git-dir=", "--work-tree=", "--namespace=",
    "--bare", "--no-replace-objects", "--exec-path", "--html-path", "--man-path", "--info-path",
    "--version", "--help",
}

-- Commands that have subcommands (git stash pop, git remote add ...)
local nested = { stash = true, remote = true, worktree = true, submodule = true, bisect = true,
                 notes = true, ["sparse-checkout"] = true, maintenance = true, bundle = true,
                 reflog = true, config = true }

-- Commands whose arguments are mostly branches, tags or commits
local ref_commands = {
    checkout = true, switch = true, branch = true, merge = true, rebase = true, log = true,
    show = true, diff = true, reset = true, ["cherry-pick"] = true, revert = true, tag = true,
    describe = true, ["range-diff"] = true, ["format-patch"] = true, shortlog = true, cherry = true,
    ["rev-parse"] = true, ["rev-list"] = true, ["merge-base"] = true, blame = true, difftool = true,
}

-- Options after which the next word is free text, not something to complete
local text_options = { ["-m"] = true, ["--message"] = true, ["-F"] = true, ["--file"] = true }

local win32 = require "lrwin32"

-- git with the user's own global options (-C dir, -c key=value), errors discarded.
-- With seconds, the output is cached that long (per current directory if per_dir).
local function Git(globals, args, seconds, per_dir)
    local cmd = "git " .. globals .. args .. " 2> NUL"
    if seconds then
        return CachedCmdOutput(cmd, seconds, per_dir and win32.GetCurrentDirectory() or nil)
    end
    return GetCmdOutput(cmd)
end

-- Commands and aliases; aliases can come from the repository's config, so cached per folder
local function Commands(globals)
    return Git(globals, "--list-cmds=list-mainporcelain,others,nohelpers,alias,list-complete", 3600, true)
end

-- The command (status, push...) is the first word after git that isn't a global option.
-- Returns its position (p itself, or after p while p is still among the global options)
-- and the global options to pass on.
-- RadLine splits "a=b" into the words "a", "=", "b": the word at j joined back up, and the index after it
local function Joined(params, j)
    local w = params[j] or ""
    j = j + 1
    while params[j] == "=" do
        w = w .. "=" .. (params[j + 1] or "")
        j = j + 2
    end
    return w, j
end

local function FindSubcommand(params, p)
    local j, globals = 2, ""
    while j < p and (params[j] or ""):sub(1, 1) == "-" do
        local w, n = Joined(params, j)     -- --git-dir=x
        if global_with_value[w] and params[n] then
            local v, m = Joined(params, n) -- -c key=value
            globals = globals .. w .. " " .. v .. " "
            j = m
        else
            if w:match("^%-%-git%-dir=") or w:match("^%-%-work%-tree=") then globals = globals .. w .. " " end
            j = n
        end
    end
    return j, globals
end

-- The words of "git <cmd> --git-completion-helper", split into options and subcommands.
-- They only change with the git version: cached for a day.
local function Helper(globals, cmd)
    local options, subcommands = {}, {}
    for _, line in ipairs(Git(globals, cmd .. " --git-completion-helper", 86400)) do
        for w in line:gmatch("%S+") do
            if w:sub(1, 1) == "-" then
                if w ~= "--" then options[#options + 1] = w end
            else
                subcommands[#subcommands + 1] = w
            end
        end
    end
    return options, subcommands
end

local function Refs(globals)
    return Git(globals, "for-each-ref --format=%(refname:short) refs/heads refs/tags refs/remotes")
end

local function Remotes(globals)
    return Git(globals, "remote")
end

local function FindPotentialGit(params, p)
    local raw = params[p] or ""
    local s = raw:gsub('"', '')
    local i = raw:sub(1, 1) == '"' and 2 or 1     -- replace the whole word (refs contain "/")
    local prev = params[p - 1] or ""
    local sub_at, globals = FindSubcommand(params, p)

    -- Before or at the command
    if p < sub_at or (p == sub_at and s:sub(1, 1) == "-") then
        if global_with_value[prev] or prev == "=" then return FindPotentialDefault(params, p) end   -- -C dir, --git-dir=dir
        return MatchPrefix(global_options, s), i
    end
    if p == sub_at then
        return MatchPrefix(Commands(globals), s), i
    end

    local sub = (params[sub_at] or ""):lower()

    -- Options of the command; --no-xxx only once you've typed "--no"
    if s:sub(1, 1) == "-" then
        local options = Helper(globals, sub)
        local f = {}
        for _, o in ipairs(MatchPrefix(options, s)) do
            if not o:match("^%-%-no%-") or s:match("^%-%-no") then f[#f + 1] = o end
        end
        return f, i
    end

    if text_options[prev] then return {}, i end

    -- After "--" everything is a path
    for j = sub_at + 1, p - 1 do
        if params[j] == "--" then return FindPotentialDefault(params, p) end
    end

    -- Which argument this is, not counting options
    local n = 1
    for j = sub_at + 1, p - 1 do
        if (params[j] or ""):sub(1, 1) ~= "-" then n = n + 1 end
    end

    if sub == "help" then
        return MatchPrefix(Commands(globals), s), i
    end

    if nested[sub] and n == 1 then
        local _, subcommands = Helper(globals, sub)
        if #subcommands > 0 then return MatchPrefix(subcommands, s), i end
    end

    if sub == "push" or sub == "fetch" or sub == "pull" then
        if n == 1 then return MatchPrefix(Remotes(globals), s), i end
        return MatchPrefix(Refs(globals), s), i
    end

    if sub == "remote" and n == 2 then
        return MatchPrefix(Remotes(globals), s), i
    end

    if sub == "stash" and n == 2 then
        return MatchPrefix(Git(globals, "stash list --format=%gd"), s), i
    end

    if ref_commands[sub] then
        local f = MatchPrefix(Refs(globals), s)
        if #f > 0 then return f, i end
        -- no branch or tag matches: probably a file (git checkout file.txt, git log path)
    end

    return FindPotentialDefault(params, p)
end

Completer("git.exe", FindPotentialGit)
