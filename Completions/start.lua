-- start: completes its options, then the program and its arguments as if typed on its own.
-- A quoted first word is the window title (start "title" prog), as cmd treats it.
local wrapper = WrapperCompleter(
    { "/d", "/i", "/min", "/max", "/separate", "/shared", "/low", "/normal", "/high", "/realtime",
      "/abovenormal", "/belownormal", "/node", "/affinity", "/wait", "/b" },
    { ["/d"] = true, ["/node"] = true, ["/affinity"] = true },
    true)
Completer("start", wrapper)
