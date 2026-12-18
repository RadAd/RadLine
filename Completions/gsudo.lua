-- gsudo: completes its options, then the elevated command as if typed on its own
-- (gsudo git checkout ma<Tab>, gsudo winget up<Tab>)
local wrapper = WrapperCompleter(
    { "-n", "--new", "-w", "--wait", "-d", "--direct", "-i", "--integrity", "-u", "--user",
      "-s", "--system", "--ti", "-k", "--reset-timestamp", "--loadProfile", "--copyns", "--copyev",
      "--chdir", "-h", "--help", "--version" },
    { ["-i"] = true, ["--integrity"] = true, ["-u"] = true, ["--user"] = true, ["--chdir"] = true })
Completer("gsudo.exe", wrapper)
