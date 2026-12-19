-- %__USERCD__%  the current folder, with %USERPROFILE% shown as ~
local win32 = require "lrwin32"

function env.__USERCD__()
    local cd = win32.GetCurrentDirectory()
    local home = (OrigGetEnvironmentVariable("USERPROFILE") or ""):gsub("[\\/]+$", "")
    -- Folder names are case-insensitive, and the profile must be the whole folder name:
    -- C:\Users\adam.old isn't under C:\Users\adam
    if home ~= "" and cd:sub(1, #home):lower() == home:lower() then
        local rest = cd:sub(#home + 1)
        if rest == "" or rest:match("^[\\/]") then
            return "~" .. rest
        end
    end
    return cd
end
