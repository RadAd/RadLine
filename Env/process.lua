-- %__PID__%   the process id of cmd
-- %__TICK__%  milliseconds since Windows started
local win32 = require "lrwin32"

function env.__PID__()
    return win32.GetProcessId(win32.GetCurrentProcess())
end

env.__TICK__ = win32.GetTickCount
