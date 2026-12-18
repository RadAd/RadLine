-- sc: subcommands, service names (only stopped ones for start, running ones for stop/pause),
-- and the "name= value" settings of query/config/create

local services = require "Completions.lib.services"

local subcommands = {
    "query", "queryex", "start", "pause", "interrogate", "continue", "stop", "config", "description",
    "failure", "failureflag", "sidtype", "privs", "managedaccount", "qc", "qdescription", "qfailure",
    "qfailureflag", "qsidtype", "qprivs", "qtriggerinfo", "qpreferrednode", "qmanagedaccount",
    "qprotection", "quserservice", "delete", "create", "control", "sdshow", "sdset", "showsid",
    "triggerinfo", "preferrednode", "GetDisplayName", "GetKeyName", "EnumDepend", "boot", "Lock", "QueryLock",
}

-- Subcommands not followed by an existing service
local no_service = { create = true, boot = true, lock = true, querylock = true, showsid = true }

-- The "name=" settings and their values
local settings = {
    query = { "type=", "state=", "bufsize=", "ri=", "group=" },
    config = { "type=", "start=", "error=", "binPath=", "group=", "tag=", "depend=", "obj=", "DisplayName=", "password=" },
}
settings.queryex = settings.query
settings.create = settings.config
local setting_values = {
    ["type="] = { "own", "share", "kernel", "filesys", "rec", "interact", "service", "driver", "all", "userservice" },
    ["state="] = { "active", "inactive", "all" },
    ["start="] = { "boot", "system", "auto", "demand", "disabled", "delayed-auto" },
    ["error="] = { "normal", "severe", "critical", "ignore" },
}

local function FindPotentialSc(params, p)
    local s = GetParam(params, p)
    local k = (params[2] or ""):sub(1, 2) == "\\\\" and 3 or 2     -- sc \\server command ...
    if p < k then return {}, 1 end
    if p == k then return MatchPrefix(subcommands, s), 1 end

    local sub = (params[k] or ""):lower()
    local v = setting_values[(params[p - 1] or ""):lower()]
    if v then return MatchPrefix(v, s), 1 end

    local f = {}
    if p == k + 1 and not no_service[sub] then
        local state = (sub == "start") and "inactive" or (sub == "stop" or sub == "pause") and "active" or "all"
        f = MatchPrefix(services.Names(state), s)
    end
    table.append(f, MatchPrefix(settings[sub], s))
    return f, 1
end

Completer("sc.exe", FindPotentialSc)
