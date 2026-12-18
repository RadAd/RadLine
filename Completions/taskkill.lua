-- taskkill: /im completes running process names, /pid process ids (from tasklist, cached for 5 s)

local function Tasks()
    local tasks = {}
    -- cached for 5 s: tasklist takes ~0.4 s
    for _, line in ipairs(CachedCmdOutput("tasklist /fo csv /nh 2> NUL", 5)) do
        local name, pid = line:match('^"([^"]*)","(%d+)"')
        if name then tasks[#tasks+1] = { name = name, pid = pid } end
    end
    return tasks
end

local function ProcessNames()
    local names = {}
    for _, t in ipairs(Tasks()) do names[#names+1] = t.name end
    names = Unique(names)
    table.sort(names, CaseInsensitiveLess)
    return names
end

local function Pids()
    local pids = {}
    for _, t in ipairs(Tasks()) do pids[#pids+1] = t.pid end
    table.sort(pids, function(a, b) return tonumber(a) < tonumber(b) end)
    return pids
end

Completer("taskkill.exe", OptionCompleter(
    { "/s", "/u", "/p", "/fi", "/pid", "/im", "/t", "/f", "/?" },
    { ["/im"] = ProcessNames, ["/pid"] = Pids },
    function() return {}, 1 end))   -- taskkill takes nothing but options
