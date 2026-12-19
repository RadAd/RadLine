-- %__USERCD__%  the current folder, with %USERPROFILE% shown as ~
local win32 = require "lrwin32"

function env.__USERCD__()
    return win32.GetCurrentDirectory():gsub("^"..OrigGetEnvironmentVariable("USERPROFILE"):escape(), "~")
end
