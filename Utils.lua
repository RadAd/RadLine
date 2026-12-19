function want(name)
    local out;
    if xpcall(
        function()  out = require(name) end,
        function(e) out = e end)
    then
        return out          -- success
    else
        return nil, out     -- error
    end
end

-- Directory listing iterator over lrwin32 FindFirstFile/FindNextFile, skipping "." and "..".
--   for name, data in win32dir("C:\\path\\*.lua") do ... end
-- data is the WIN32_FIND_DATA table (dwFileAttributes, cFileName, ...). The same table is
-- reused on every step: copy any fields you want to keep.
-- Breaking out of the loop early leaves the find handle open until the Lua state closes.
function win32dir(pattern)
    local win32 = require "lrwin32"
    local data = {}
    local h = win32.FindFirstFile(pattern, data)
    if h == win32.INVALID_HANDLE_VALUE then return function() end end
    local first = true
    return function()
        while h do
            if first then
                first = false
            elseif not win32.FindNextFile(h, data) then
                win32.FindClose(h)
                h = nil
                return
            end
            if data.cFileName ~= "." and data.cFileName ~= ".." then
                return data.cFileName, data
            end
        end
    end
end

-- The folders RadLine loads scripts from, highest priority first: each "<dir>\?.lua" entry of
-- package.path. RadLine.dll sets these to
--   %LOCALAPPDATA%\RadSoft\RadLine   your own scripts
--   <install folder>\Site           scripts for every user of this computer
--   the install folder               the installed scripts (above RadLine.dll's AMD64\ or x86\)
function RadLineDirs()
    local dirs, seen = {}, {}
    for pattern in package.path:gmatch("[^;]+") do
        local dir = pattern:match("^(.*)[\\/]%?%.lua$")
        if dir and not seen[dir:lower()] then
            seen[dir:lower()] = true
            dirs[#dirs + 1] = dir
        end
    end
    return dirs
end

-- Runs every *.lua in the <subdir> folder of each RadLineDirs() folder, in alphabetical order of
-- file name (so a later file can change what an earlier one set).
-- A file in a higher-priority folder replaces the one with the same name in a lower one: to
-- change an installed Completions\git.lua, put your own Completions\git.lua in
-- %LOCALAPPDATA%\RadSoft\RadLine; an empty file turns it off.
-- Subfolders (such as Completions\lib\) aren't run: they're for require.
-- A file with an error is skipped so the rest still run.
-- Returns the error messages and the paths of the files run.
function LoadScripts(subdir)
    local win32 = require "lrwin32"
    local files = {}    -- lowercase name -> path
    local dirs = RadLineDirs()
    for d = #dirs, 1, -1 do     -- lowest priority first, so higher ones replace
        local dir = dirs[d] .. "\\" .. subdir
        for name, data in win32dir(dir .. "\\*.lua") do
            -- name check too: *.lua also matches e.g. foo.luac through its 8.3 short name
            if (data.dwFileAttributes & win32.FILE_ATTRIBUTE.DIRECTORY) == 0
               and name:lower():match("%.lua$") then
                files[name:lower()] = dir .. "\\" .. name
            end
        end
    end

    local names = {}
    for name in pairs(files) do names[#names + 1] = name end
    table.sort(names)

    local errors, loaded = {}, {}
    for _, name in ipairs(names) do
        local ok, err = pcall(dofile, files[name])
        if ok then
            loaded[#loaded + 1] = files[name]
        else
            errors[#errors + 1] = err
        end
    end
    return errors, loaded
end

function string.split(s, sep)
    local fields = {}

    local sep = sep or " "
    local pattern = string.format("([^%s]+)", sep)
    s:gsub(pattern, function(c) fields[#fields + 1] = c end)

    return fields
end

do
  local matches =
  {
    ["^"] = "%^";
    ["$"] = "%$";
    ["("] = "%(";
    [")"] = "%)";
    ["%"] = "%%";
    ["."] = "%.";
    ["["] = "%[";
    ["]"] = "%]";
    ["*"] = "%*";
    ["+"] = "%+";
    ["-"] = "%-";
    ["?"] = "%?";
    ["\0"] = "%z";
  }

  string.escape = function(s)
    return s:gsub(".", matches)
  end
end

function string.beginswith(s, t)
    -- TODO better? s:sub(1, #t) == t
    return s:find("^"..t:escape()) ~= nil
end

function string.endswith(s, t)
    -- TODO better? s:sub(-#t) == t
    return s:find(t:escape().."$") ~= nil
end

function string.replace(str, this, that)
    -- return str:gsub(regexEscape(this), that:gsub("%%", "%%%%")) -- For some unknown reason this isn't working
    local t = that:gsub("%%", "%%%%") -- only % needs to be escaped for 'that'
    return str:gsub(this:escape(), t)
end

function table.contains(table, element)
  for _, value in pairs(table) do
    if value == element then
      return true
    end
  end
  return false
end

function table.append(t, ...)
    for i,v in ipairs({...}) do
        for ii,vv in ipairs(v) do
            t[#t+1] = vv
        end
    end
    return t
end

-- TODO can I make beginswith a parameter?
function table.append_if(t, s, ...)
    for i,v in ipairs({...}) do
        for ii,vv in ipairs(v) do
            if vv:lower():beginswith(s) then
                t[#t+1] = vv
            end
        end
    end
    return t
end
