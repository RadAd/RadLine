-- less: options as listed in less --help, without their placeholders ("--buffers=[N]" -> "--buffers=")
command_options["less.exe"] = CleanOptions({
    "--help", "--search-skip-screen", "--SEARCH-SKIP-SCREEN", "--buffers=[N]", "--auto-buffers", "--clear-screen", "--dumb", "--color=", "--quit-at-eof",
    "--QUIT-AT-EOF", "--force", "--quit-if-one-screen", "--hilite-search", "--HILITE-SEARCH", "--max-back-scroll=[N]", "--ignore-case", "--IGNORE-CASE",
    "--jump-target=[N]", "--status-column", "--lesskey-file=<file>", "--quit-on-intr", "--no-lessopen", "--long-prompt", "--LONG-PROMPT", "--line-numbers",
    "--LINE-NUMBERS", "--log-file=[file]", "--LOG-FILE=[file]", "--pattern=[pattern]", "--prompt=[prompt]", "--quiet", "--QUIET", "--silent", "--SILENT",
    "--raw-control-chars", "--RAW-CONTROL-CHARS", "--squeeze-blank-lines", "--chop-long-lines", "--tag=[tag]", "--tag-file=[tagsfile]", "--underline-special",
    "--UNDERLINE-SPECIAL", "--version", "--hilite-unread", "--HILITE-UNREAD", "--tabs=[N[,...]]", "--no-init", "--max-forw-scroll=[N]", "--window=[N]",
    "--quotes=[c[c]]", "--tilde", "--shift=[N]", "--exit-follow-on-close", "--file-size", "--follow-name", "--header=[L[,C[,N]]]", "--incsearch",
    "--intr=[C]", "--lesskey-context=text", "--lesskey-src=file", "--line-num-width=[N]", "--match-shift=[N]", "--modelines=[N]", "--mouse",
    "--no-keypad", "--no-histdups", "--no-number-headers", "--no-search-header-lines", "--no-search-header-columns", "--no-search-headers",
    "--no-vbell", "--redraw-on-quit", "--rscroll=[C]", "--save-marks", "--search-options=[EFKNRW-]", "--show-preproc-errors", "--proc-backspace", "--PROC-BACKSPACE",
    "--proc-return", "--PROC-RETURN", "--proc-tab", "--PROC-TAB", "--status-col-width=[N]", "--status-line", "--use-backslash", "--use-color", "--wheel-lines=[N]", "--wordwrap"
})
