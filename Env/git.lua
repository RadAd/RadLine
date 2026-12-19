-- %__GITROOT__%    the root folder of the git repository the current folder is in
-- %__GITBRANCH__%  the current git branch, or the short commit when it is detached
--
-- Reads .git\HEAD directly instead of spawning git (this runs on every prompt)
local win32 = require "lrwin32"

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
