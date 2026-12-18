-- wsl: options, and distribution names for the options that take one (from wsl -l -q)

local function Distros()
    local r = {}
    -- WSL_UTF8=1: otherwise wsl writes UTF-16
    for _, line in ipairs(GetCmdOutput("set WSL_UTF8=1& wsl -l -q 2> NUL")) do
        line = line:gsub("%z", ""):gsub("%s+$", "")
        if line ~= "" then r[#r+1] = line end
    end
    return r
end

Completer("wsl.exe", OptionCompleter({
    "-d", "--distribution", "--distribution-id", "-u", "--user", "-e", "--exec", "--cd", "--shell-type",
    "--system", "-l", "--list", "--all", "--running", "-q", "--quiet", "-v", "--verbose", "-o", "--online",
    "--install", "--no-launch", "--web-download", "--shutdown", "-t", "--terminate", "--unregister",
    "-s", "--set-default", "--set-version", "--set-default-version", "--export", "--import",
    "--import-in-place", "--mount", "--unmount", "--manage", "--status", "--update", "--debug-shell",
    "--version", "--help",
}, {
    ["-d"] = Distros, ["--distribution"] = Distros, ["-t"] = Distros, ["--terminate"] = Distros,
    ["--unregister"] = Distros, ["-s"] = Distros, ["--set-default"] = Distros,
    ["--set-version"] = Distros, ["--export"] = Distros, ["--manage"] = Distros,
    ["--shell-type"] = { "standard", "login", "none" },
}))
