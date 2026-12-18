require "RadLine"

-- Generic default; a Completions\ping.lua can replace it with your own list of common servers
command_command["ping.exe"] = { "www.google.com" }

-- Load the completion files, one per app: Completions\*.lua from each RadLine folder (see
-- LoadScripts in Utils.lua). Add your own in %LOCALAPPDATA%\RadSoft\RadLine\Completions\.
-- A UserRadLine.lua there replaces this file: it needs require "RadLine" (for FindPotential),
-- and can call LoadScripts("Completions") to keep the completion files.
-- A file with an error is skipped; its message is kept in UserRadLineErrors.
UserRadLineErrors = LoadScripts("Completions")
