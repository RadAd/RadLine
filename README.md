RadLine
=======

Improved command line completion for cmd.exe

![Windows](https://img.shields.io/badge/platform-Windows-blue.svg)
[![Releases](https://img.shields.io/github/release/RadAd/RadLine.svg)](https://github.com/RadAd/RadLine/releases/latest)
[![commits-since](https://img.shields.io/github/commits-since/RadAd/RadLine/latest.svg)](https://github.com/RadAd/RadLine/commits/master)
[![Build](https://img.shields.io/appveyor/ci/RadAd/RadLine.svg)](https://ci.appveyor.com/project/RadAd/RadLine)

Dependencies
-------
+ ![minhook](https://img.shields.io/badge/minhook-a29d6c5-blue) [![Minhook](https://img.shields.io/github/commits-since/m417z/minhook/a29d6c5)](https://github.com/m417z/minhook/commits/multihook/)


Details
-------

`RLoadDll.exe` injects the `RadLine.dll` into `cmd.exe` process.

On startup the `RadLine.dll` replaces the `ReadConsole` function with its own. This allows it to intercept the command line completion behaviour.

Command line completion
-----------------------

This was the main reason for creating this utility. Completion is looked up using the lua script [RadLine.lua](RadLine.lua).
The function `FindPotential` is called with the current command line and returns an array of potential matches.
The matches are then listed under the current line.

Customizing
-----------

RadLine looks for its scripts in these folders, first match wins:

1. `%LOCALAPPDATA%\RadSoft\RadLine` - your own customizations
2. `Site` in the folder `RadLine.dll` is in - customizations for every user of the computer
3. the folder `RadLine.dll` is in - the installed scripts

Only administrators can write to `Site` when RadLine is installed in `Program Files`. The installer doesn't put files there, so upgrades leave it alone.

Completions for each program are in `Completions\*.lua`, and dynamic environment variables in `Env\*.lua`.
All of these files are run from every folder, in alphabetical order of file name.
A file replaces the one with the same name in a folder lower in the list.

| To | Do this in `%LOCALAPPDATA%\RadSoft\RadLine` |
|----|----------------------------------------------|
| Add completions for a program | Add `Completions\myprog.lua` |
| Change the installed completions for a program | Add your own `Completions\git.lua` |
| Turn off the installed completions for a program | Add an empty `Completions\git.lua` |
| Add a dynamic environment variable | Add `Env\mine.lua` with e.g. `function env.__WEEK__() return os.date("%V") end` |

For example, `Completions\ping.lua`:
```lua
command_command["ping.exe"] = { "www.google.com", "myserver" }
```

To take over completely, put your own `UserRadLine.lua` or `UserRadEnv.lua` in one of these folders: it replaces the installed one.
- `UserRadLine.lua` needs `require "RadLine"` (for `FindPotential`), and can call `LoadScripts("Completions")` to keep the completion files.
- `UserRadEnv.lua` needs a `GetEnvironmentVariable(name)` function, and can call `LoadScripts("Env")` to keep the `Env` files.

Run the tests with `lua tests\run.lua` (add `-q` to show only failures, skips and the summary).

Syntax highlighting
-------------------

With RadLine's own line editor the command line is coloured as you type:

```
set RADLINE=2
```

| Colour | What |
|--------|------|
| Green | a command that was found: a program or script in the current folder, on `PATH`, or the path typed |
| Red | a command that wasn't found (left uncoloured when it could be in a network folder on `PATH`, which isn't checked) |
| Cyan | an internal command (`dir`, `cd`, `echo` ...), a doskey alias, a keyword (`if` ... `else`, `for` ... `do`) or a `:label` |
| Dark cyan | an option: `/b`, `-v`, `--name`, and `/out:` `--name=` before a value |
| White | an existing file or folder, or a wildcard that matches one, relative to the current folder |
| Dark yellow | a "quoted string" |
| Magenta | a variable: `%NAME%`, `!NAME!`, `%1`, `%~dp0`, `%%i` |
| Yellow | an operator: `&` `&&` `\|` `\|\|` `>` `>>` `<` `2>&1` `(` `)` `@` `^` |
| Grey | a comment: `rem ...`, `:: ...` |

The background colour is kept. To turn it off: `set RADLINE_HIGHLIGHT=0`.
Text typed for `set /p` or at a `More?` prompt isn't coloured.
Network paths (`\\server\share`, `//server/share` and mapped network drives) aren't checked, as a server that doesn't answer would stop the typing: commands and files there are left uncoloured.
The default editor (`RADLINE=1`) isn't coloured: there cmd itself echoes the keys, so RadLine doesn't see them as they are typed.

Auto terminate batch file
-------------------------

To enable:

```
set RADLINE_AUTO_TERMINATE_BATCH=1
```

This setting will auto-respond `y` to the `Terminate batch job (Y/N)?` prompt.

Expand Tilde
------------

The `~` at the start of an argument is expanded to `%USERPROFILE%`.

Pre command execution
----------------------

The contents of the environment variable `RADLINE_PRE` are prepended to the current command.

For example:
```
set RADLINE_PRE=echo Start
```

Post command execution
----------------------

The contents of the environment variable `RADLINE_POST` are appended to the current command.

The whole line, including the post command, is expanded before the command runs,
so `%ERRORLEVEL%` in `RADLINE_POST` itself would be the error level of the previous command.
Use a batch file instead, as its contents are expanded when it runs.

For example, `RadLinePost.bat`:
```
@if %ERRORLEVEL% neq 0 echo Error: %ERRORLEVEL%
@exit /b %ERRORLEVEL%
```
```
set RADLINE_POST=%USERPROFILE%\RadLinePost.bat
```
The `exit /b %ERRORLEVEL%` keeps the error level of the command.

Dynamic environment variables
-----------------------------

`__PID__` will show the process id of the cmd process.

`PROMPT` environment variables in the prompt variable will also be expanded.

`set foo=%(cmd /c echo bar)%` the command in the brackets will expand to the output of the command.

Install
-------

To install, download the [zip](https://github.com/RadAd/RadLine/releases/latest) and decompress to `%APPDATA%\Radsoft\RadLine`

Add the following lines to your cmd startup script:
```
set RADLINEDIR=%APPDATA%\Radsoft\RadLine
"%RADLINEDIR%\RLoadDll.exe" /d - "%RADLINEDIR%\RadLine.dll"
```
