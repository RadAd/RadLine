-- %__GITROOT__%      the root folder of the git repository the current folder is in
-- %__GITREPO__%      the name of that folder
-- %__GITDIR__%       its git folder, usually %__GITROOT__%\.git
-- %__GITBRANCH__%    the current branch, or the short commit when it is detached
-- %__GITCOMMIT__%    the short commit of HEAD
-- %__GITSTATE__%     what is in progress: REBASING, AM, MERGING, CHERRY-PICKING, REVERTING or BISECTING
-- %__GITUPSTREAM__%  the branch's upstream, such as origin/main
-- %__GITREMOTE__%    the URL of the upstream's remote, or of origin
-- %__GITSTASH__%     the number of stashes
-- Each is empty (unset) when it doesn't apply, eg outside a repository or with no stashes,
-- so a default can follow: %__GITSTATE__??clean%.
--
-- Reads the files in .git instead of running git, so they are quick.
-- GitInfo(dir) gives them all for any folder, for your own Env files.
local win32 = require "lrwin32"

local function ReadFile(path)
    local f = io.open(path, "rb")
    if not f then return nil end
    local s = f:read("a")
    f:close()
    return s
end

local function ReadLine(path)
    local s = ReadFile(path)
    return s and s:match("^[^\r\n]*")
end

local function Exists(path)
    local f = io.open(path, "rb")
    if f then f:close() end
    return f ~= nil
end

local function IsAbsolute(path)
    return path:match("^%a:") or path:match("^\\\\")
end

-- Takes out the . and .. of a path: a submodule's git dir is given as ..\.git\modules\name
local function Normalize(path)
    local parts = {}
    for part in path:gmatch("[^\\]+") do
        if part == ".." and #parts > 1 and parts[#parts] ~= ".." then
            parts[#parts] = nil
        elseif part ~= "." then
            parts[#parts + 1] = part
        end
    end
    return (path:match("^\\\\") and "\\\\" or "") .. table.concat(parts, "\\")
end

-- Walks up from dir. Returns the repo root and the git dir,
-- following the "gitdir: ..." file used by worktrees and submodules.
local function FindGitDir(dir)
    while dir do
        local gitdir = dir.."\\.git"
        if Exists(gitdir.."\\HEAD") then
            return dir, gitdir
        end
        local target = (ReadLine(gitdir) or ""):match("^gitdir:%s*(.-)%s*$")    -- .git as a file
        if target then
            target = target:gsub("/", "\\")
            if not IsAbsolute(target) then
                target = dir.."\\"..target
            end
            return dir, Normalize(target)
        end
        dir = dir:match("^(.*)\\[^\\]+$")
    end
end

-- The folder with the refs, config and stash: a worktree's git dir names it in its commondir file
local function CommonDir(gitdir)
    local common = ReadLine(gitdir.."\\commondir")
    if not common or common == "" then return gitdir end
    common = common:gsub("/", "\\")
    return Normalize(IsAbsolute(common) and common or gitdir.."\\"..common)
end

-- The commit of a ref such as refs/heads/main: from its own file, or else packed-refs
local function ResolveRef(common, ref)
    local sha = ReadLine(common.."\\"..ref:gsub("/", "\\"))
    if sha and sha:match("^%x+$") then return sha end
    for line in (ReadFile(common.."\\packed-refs") or ""):gmatch("[^\r\n]+") do
        local s, name = line:match("^(%x+) (%S+)$")
        if name == ref then return s end
    end
end

-- The config file as "section.subsection.key" = value, the last value of a key winning, as in git
local function ReadConfig(common)
    local config, section = {}, nil
    for line in (ReadFile(common.."\\config") or ""):gmatch("[^\r\n]+") do
        local name, sub = line:match('^%s*%[([%w%.%-]+)%s+"(.*)"%]')
        if name then
            section = name:lower().."."..sub
        else
            name = line:match("^%s*%[([%w%.%-]+)%]")
            if name then
                section = name:lower()
            elseif section then
                local key, value = line:match("^%s*([%w%-]+)%s*=%s*(.-)%s*$")
                if key then
                    config[section.."."..key:lower()] = value:match('^"(.*)"$') or value
                end
            end
        end
    end
    return config
end

-- What is in progress, the same as git's own prompt shows
local function State(gitdir)
    if Exists(gitdir.."\\rebase-merge\\head-name") or Exists(gitdir.."\\rebase-apply\\rebasing") then
        return "REBASING"
    elseif Exists(gitdir.."\\rebase-apply\\applying") then
        return "AM"
    elseif Exists(gitdir.."\\MERGE_HEAD") then
        return "MERGING"
    elseif Exists(gitdir.."\\CHERRY_PICK_HEAD") then
        return "CHERRY-PICKING"
    elseif Exists(gitdir.."\\REVERT_HEAD") then
        return "REVERTING"
    elseif Exists(gitdir.."\\BISECT_LOG") then
        return "BISECTING"
    end
end

-- Information about the git repository dir is in (default: the current folder), or nil outside one:
--   root gitdir name branch commit state upstream remote stash
-- branch is the short commit when detached (the branch being rebased during a rebase),
-- the other fields are nil when they don't apply.
function GitInfo(dir)
    local root, gitdir = FindGitDir(dir or win32.GetCurrentDirectory())
    if not root then return nil end
    local common = CommonDir(gitdir)
    local info = { root = root, gitdir = gitdir, name = root:match("[^\\]+$") or root }

    local head = ReadLine(gitdir.."\\HEAD") or ""
    local ref = head:match("^ref:%s*(%S+)")
    local sha
    if ref then
        info.branch = ref:match("^refs/heads/(.+)") or ref
        sha = ResolveRef(common, ref)     -- nil on a new branch with no commits yet
    else
        sha = head:match("^%x+$")
        local rebasing = ReadLine(gitdir.."\\rebase-merge\\head-name") or ReadLine(gitdir.."\\rebase-apply\\head-name")
        info.branch = rebasing and rebasing:match("^refs/heads/(.+)") or (sha and sha:sub(1, 7))
    end
    info.commit = sha and sha:sub(1, 7)
    info.state = State(gitdir)

    local config = ReadConfig(common)
    local remote
    if ref and info.branch then
        remote = config["branch."..info.branch..".remote"]
        local merge = config["branch."..info.branch..".merge"]
        if remote and merge then
            local upstream = merge:match("^refs/heads/(.+)") or merge
            info.upstream = remote == "." and upstream or remote.."/"..upstream
        end
    end
    if remote == "." then remote = nil end
    info.remote = config["remote."..(remote or "origin")..".url"]

    local stash = 0
    for _ in (ReadFile(common.."\\logs\\refs\\stash") or ""):gmatch("[^\r\n]+") do stash = stash + 1 end
    info.stash = stash > 0 and stash or nil

    return info
end

-- %__GIT<field>%: the field of GitInfo for the current folder, "" when it doesn't apply
local function Field(field)
    return function()
        local info = GitInfo()
        local v = info and info[field]
        return v ~= nil and tostring(v) or ""
    end
end

env.__GITROOT__ = Field("root")
env.__GITREPO__ = Field("name")
env.__GITDIR__ = Field("gitdir")
env.__GITBRANCH__ = Field("branch")
env.__GITCOMMIT__ = Field("commit")
env.__GITSTATE__ = Field("state")
env.__GITUPSTREAM__ = Field("upstream")
env.__GITREMOTE__ = Field("remote")
env.__GITSTASH__ = Field("stash")
