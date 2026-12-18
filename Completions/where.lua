-- where: programs on the PATH, or folders after /r
local function FindPotentialWhere(params, p)
    local s, i = GetParam(params, p)
    if p > 1 and (params[p - 1] or ""):upper() == "/R" then   -- the options list offers "/r"
        return FindFiles(s .. "*", FindFilesE.DirOnly), i
    end
    return FindPathExeFiles(s), i
end

command_fn["where.exe"] = FindPotentialWhere
command_options["where.exe"] = { "/r", "/q", "/f", "/t" }
