-- Windows services, shared by sc.lua and net.lua:  local services = require "Completions.lib.services"
-- (lib\ isn't loaded with the Completions files, only by require)

local M = {}

-- Service names, sorted; state is "active" (running, the default), "inactive" or "all".
-- Not cached: sc query is fast (~30 ms) and services start and stop.
function M.Names(state)
    local names = {}
    local cmd = "sc query" .. (state and state ~= "active" and (" state= " .. state) or "") .. " 2> NUL"
    for _, line in ipairs(GetCmdOutput(cmd)) do
        local name = line:match("^SERVICE_NAME:%s*(.-)%s*$")
        if name then names[#names+1] = name end
    end
    table.sort(names, CaseInsensitiveLess)
    return names
end

return M
