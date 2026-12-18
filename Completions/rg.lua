-- rg (ripgrep): options read from rg --help, so they match the installed version;
-- file types for -t/-T from rg --type-list, and the values of --color, --sort, --engine

local function Options()
    local r = {}
    -- cached for a day
    for _, line in ipairs(CachedCmdOutput("rg --help 2> NUL", 86400)) do
        if line:match("^    %-") then                -- option lines; descriptions are indented further
            for o in line:gmatch("%-%-?[%w][%w%-]*=?") do r[#r+1] = o end
        end
    end
    return r
end

local function Types()
    local r = {}
    for _, line in ipairs(CachedCmdOutput("rg --type-list 2> NUL", 86400)) do
        local name = line:match("^([^:]+):")
        if name then r[#r+1] = name end
    end
    return r
end

local sort = { "none", "path", "modified", "accessed", "created" }

Completer("rg.exe", OptionCompleter(Options, {
    ["-t"] = Types, ["--type"] = Types, ["-T"] = Types, ["--type-not"] = Types,
    ["--color"] = { "never", "auto", "always", "ansi" },
    ["--sort"] = sort, ["--sortr"] = sort,
    ["--engine"] = { "default", "pcre2", "auto" },
}))
