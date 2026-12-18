-- net: subcommands; services for start (stopped ones), stop and pause (running ones), continue

local services = require "Completions.lib.services"

local subcommands = {
    "accounts", "computer", "config", "continue", "file", "group", "help", "helpmsg", "localgroup",
    "pause", "print", "session", "share", "start", "statistics", "stop", "time", "use", "user", "view",
}

local service_state = { start = "inactive", stop = "active", pause = "active", continue = "all" }

local function FindPotentialNet(params, p)
    local s = GetParam(params, p)
    local sub = (params[2] or ""):lower()
    if p == 2 or (p == 3 and sub == "help") then
        return MatchPrefix(subcommands, s), 1
    end
    if p == 3 and service_state[sub] then
        return MatchPrefix(services.Names(service_state[sub]), s), 1
    end
    return FindPotentialDefault(params, p)
end

Completer("net.exe", FindPotentialNet)
