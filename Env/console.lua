-- %__CPI__%, %__CPO__%                      the console's input and output code pages
-- %__CONSOLEWIDTH__%, %__CONSOLEHEIGHT__%   the size of the visible console window, not the scrollback buffer
local win32 = require "lrwin32"

env.__CPI__ = win32.GetConsoleCP
env.__CPO__ = win32.GetConsoleOutputCP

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
