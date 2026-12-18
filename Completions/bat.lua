-- bat: options (as listed in bat --help) and the values of the options that take one

local options = CleanOptions({
    "--show-all", "--nonprintable-notation <notation>", "--binary <behavior>", "--plain...", "--language <language>",
    "--highlight-line <N:M>", "--file-name <name>", "--diff", "--diff-context <N>", "--tabs <T>", "--wrap <mode>",
    "--chop-long-lines", "--terminal-width <width>", "--number", "--color <when>", "--italic-text <when>",
    "--decorations <when>", "--force-colorization", "--paging <when>", "--pager <command>", "--map-syntax <glob:syntax>",
    "--ignored-suffix <ignored-suffix>", "--theme <theme>", "--theme-light <theme>", "--theme-dark <theme>",
    "--list-themes", "--squeeze-blank", "--squeeze-limit <squeeze-limit>", "--strip-ansi <when>", "--style <components>",
    "--line-range <N:M>", "--list-languages", "--unbuffered", "--completion <SHELL>", "--diagnostic", "--acknowledgements",
    "--set-terminal-title", "--help", "--version",
    "-A", "-p", "-l", "-H", "-d", "-n", "-r", "-S", "-P", "-u",
})

local function Themes()
    return CachedCmdOutput("bat --list-themes 2> NUL", 86400)        -- a day
end

-- Language names from "Name:ext,ext", quoted if they contain a space
local function Languages()
    local r = {}
    for _, line in ipairs(CachedCmdOutput("bat --list-languages 2> NUL", 86400)) do
        local name = line:match("^([^:]+):")
        if name then r[#r+1] = name:find(" ") and ('"' .. name .. '"') or name end
    end
    return r
end

local when = { "auto", "never", "always" }

local values = {
    ["--theme"] = Themes, ["--theme-light"] = Themes, ["--theme-dark"] = Themes,
    ["--language"] = Languages, ["-l"] = Languages,
    ["--color"] = when, ["--italic-text"] = when, ["--decorations"] = when, ["--paging"] = when,
    ["--strip-ansi"] = when,
    ["--wrap"] = { "auto", "never", "character" },
    ["--binary"] = { "no-printing", "as-text" },
    ["--nonprintable-notation"] = { "caret", "unicode" },
    ["--completion"] = { "bash", "fish", "zsh", "ps1" },
    ["--style"] = { "default", "full", "auto", "plain", "changes", "header", "header-filename",
                    "header-filesize", "grid", "rule", "numbers", "snip" },
}

Completer("bat.exe", OptionCompleter(options, values))
