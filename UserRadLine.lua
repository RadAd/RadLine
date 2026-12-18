require "RadLine"

-- Generic default; Completions\ping.lua replaces it with your own list of common servers
command_command["ping.exe"] = { "www.google.com" }

-- Load every *.lua in the Completions\ folder next to this file, one file per app,
-- in alphabetical order (later files override earlier ones and the settings above).
-- Subfolders such as Completions\lib\ aren't loaded: they're for require.
-- A file with an error is skipped so the rest still load; its message is kept in
-- UserRadLineErrors.
UserRadLineErrors = {}
do
    local win32 = require "lrwin32"
    local self = debug.getinfo(1, "S").source:match("^@(.*)$")
                 or package.searchpath("UserRadLine", package.path)
    local dir = ((self and self:match("^(.*)[\\/]")) or ".") .. "\\Completions"

    local names = {}
    for name, data in win32dir(dir .. "\\*.lua") do
        -- name check too: *.lua also matches e.g. foo.luac through its 8.3 short name
        if (data.dwFileAttributes & win32.FILE_ATTRIBUTE.DIRECTORY) == 0
           and name:lower():match("%.lua$") then
            names[#names + 1] = name
        end
    end
    table.sort(names, CaseInsensitiveLess)

    for _, name in ipairs(names) do
        local ok, err = pcall(dofile, dir .. "\\" .. name)
        if not ok then UserRadLineErrors[#UserRadLineErrors + 1] = err end
    end
end
