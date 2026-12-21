RadLine
=======

Improved command line completion for cmd.exe

[![Build](https://github.com/RadAd/RadLine/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/RadAd/RadLine/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/RadAd/RadLine)](https://github.com/RadAd/RadLine/releases/latest)
![GitHub Downloads](https://img.shields.io/github/downloads/RadAd/RadLine/total)
[![GitHub Commits Since Latest](https://img.shields.io/github/commits-since/RadAd/RadLine/latest)](https://github.com/RadAd/RadLine/commits/master)
![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D4?logo=windows&logoColor=white)
![Architectures](https://img.shields.io/badge/arch-x64%20%7C%20x86-2F5C8F)
[![Visual Studio 2026](https://img.shields.io/badge/Visual%20Studio-2026-5C2D91)](#building)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![Lua 5.4](https://img.shields.io/badge/Lua-5.4-000080?logo=lua&logoColor=white)

Install
-------

Download `RadLineSetup.exe` from the [latest release](https://github.com/RadAd/RadLine/releases/latest) and run it.
It installs for the current user, to `%APPDATA%\Radsoft\RadLine`, without needing admin rights.
Its "Load RadLine in every cmd window" option adds RadLine to cmd's `AutoRun` setting (in `HKEY_CURRENT_USER\Software\Microsoft\Command Processor`), keeping anything else there.
RadLine is then loaded into every cmd whose input is the console, including the `cmd /c` that scripts run in a console window,
but not one whose input is redirected from a file or a pipe.
Leave the option off if your cmd startup script already loads RadLine.
Uninstalling takes RadLine out of `AutoRun` again.

Cmd windows that are open keep the RadLine they loaded until they close, so installing a new version or uninstalling doesn't need them closed.
The old files they use are moved to `%TEMP%`, and the next install deletes the ones no longer in use.

Or, without the installer, download the [zip](https://github.com/RadAd/RadLine/releases/latest) and decompress it to `%APPDATA%\Radsoft\RadLine`,
and add this line to your cmd startup script:
```
"%APPDATA%\Radsoft\RadLine\%PROCESSOR_ARCHITECTURE%\RadLineInject.exe"
```

The installer and the zip have the 64-bit and 32-bit builds, in the folders `AMD64` and `x86`, named as `%PROCESSOR_ARCHITECTURE%` is in each kind of cmd,
so the same line loads the one that matches, in the 32-bit cmd (`%windir%\SysWOW64\cmd.exe`) too.
The scripts are at the top of the folder, shared by both.

How it works
------------

`RadLineInject.exe` loads the `RadLine.dll` beside it into the `cmd.exe` that runs it.

On startup `RadLine.dll` replaces the `ReadConsole` function with its own, so it sees each command line as it is read,
and the `GetEnvironmentVariable` function, to add dynamic environment variables,
and the `CreateProcess` functions, to keep [private variables](#private-variables) from the programs cmd starts.

Settings
--------

RadLine is set up with environment variables:

| Variable | Default | |
|----------|---------|-|
| `RADLINE` | `2` | `0` off, `1` cmd's own line editor, `2` RadLine's own line editor |
| `RADLINE_HIGHLIGHT` | `1` | `0` turns off [syntax highlighting](#syntax-highlighting) |
| `RADLINE_TILDE` | `1` | `0` turns off [expanding `~`](#expand-tilde) |
| `RADLINE_PRIVATE_PREFIX` | `_;RADLINE` | [variables beginning with these](#private-variables) aren't passed to the programs cmd starts |
| `RADLINE_AUTO_TERMINATE_BATCH` | `0` | `1` [answers `Terminate batch job (Y/N)?`](#auto-terminate-batch-file) |
| `RADLINE_PRE` | | a command to [run before each command](#pre-and-post-command-execution) |
| `RADLINE_POST` | | a command to [run after each command](#pre-and-post-command-execution) |
| `RADLINE_PREPOST_LINES` | `1` | `0` [joins](#joined-into-one-line) the pre and post commands into the command's line |
| `RAD_HISTORY_PIPE` | | a program to [pick from the history](#history) with F7, in place of the list |
| `RADLINE_WINGET_PACKAGES` | `0` | `1` [completes](#command-line-completion) winget package names: it searches the online sources, 2-5 s, cached for an hour |

Command line completion
-----------------------

This was the main reason for creating this utility. Press Tab to complete the word at the cursor.
Completion is looked up using the lua script [RadLine.lua](RadLine.lua).
The function `FindPotential` is called with the current command line and returns an array of potential matches.
When there is more than one, they are listed under the current line.
A completion that takes a while (eg winget package names with `RADLINE_WINGET_PACKAGES=1`) shows a spinner after the line until it is done.

Ctrl+E expands the environment variables in the line, so you can see or change what will run.

Customizing
-----------

RadLine looks for its scripts in these folders, first match wins:

1. `%LOCALAPPDATA%\RadSoft\RadLine` - your own customizations
2. `Site` in the folder RadLine is installed in - customizations for every user of the computer
3. the folder RadLine is installed in - the installed scripts (`RadLine.dll` is in its `AMD64` and `x86` folders)

When RadLine is installed where only administrators can write, such as `Program Files`, only they can change `Site`.
Nothing is shipped in `Site`, so upgrades leave it alone.

Completions for each program are in `Completions\*.lua`, and dynamic environment variables in `Env\*.lua`.
All of these files are run from every folder, in alphabetical order of file name.
A file replaces the one with the same name in a folder lower in the list.
They run after [RadLine.lua](RadLine.lua), so they can change anything it defines, even replace `FindPotential` or `GetEnvironmentVariable`.
Name a file to run after the others, such as `zz_mine.lua`, to change what they set up.

| To | Do this in `%LOCALAPPDATA%\RadSoft\RadLine` |
|----|----------------------------------------------|
| Add completions for a program | Add `Completions\myprog.lua` |
| Change the installed completions for a program | Add your own `Completions\git.lua` |
| Turn off the installed completions for a program | Add an empty `Completions\git.lua` |
| Add a dynamic environment variable | Add `Env\mine.lua` with e.g. `function env.__WEEK__() return os.date("%V") end` |
| Change or turn off installed dynamic environment variables | Add your own, or an empty, `Env\git.lua` |

For example, `Completions\ping.lua`:
```lua
command_command["ping.exe"] = { "www.google.com", "myserver" }
```

To take over completely, put your own `RadLine.lua` in one of these folders: it replaces the installed one.
It needs a `FindPotential(params, p)` function for completion and a `GetEnvironmentVariable(name)` function
for the dynamic environment variables, and can call `LoadScripts("Completions")` and `LoadScripts("Env")` to keep those files.

Run the tests with `lua tests\run.lua` (add `-q` to show only failures, skips and the summary).

RadLine's line editor
---------------------

RadLine replaces cmd's own line editor with its own, which adds syntax highlighting, a history list and more keys.
`set RADLINE=1` goes back to cmd's own editor (completion still works with Tab).

| Key | |
|-----|-|
| Left, Right | move the cursor, a word at a time with Ctrl |
| Home, End | move to the start or end of the line |
| Ctrl+Home, Ctrl+End | delete to the start or end of the line |
| Up, Down (or F5) | the previous or next command in the history |
| Page Up, Page Down | the oldest or newest command in the history |
| F8 | the next older command that starts with the text before the cursor |
| F1, F3 | copy one character, or the rest, of the last command |
| F2 _x_ | copy the last command up to the character _x_ |
| F4 _x_ | delete up to the character _x_ |
| F6 | insert Ctrl+Z (end of file) |
| Backspace, Delete | delete a character, or a word with Ctrl |
| Esc | clear the line |
| Insert | switch between insert and overwrite |
| Ctrl+V | paste: each line but the last runs as a command, as if typed, and the last is left to edit |
| Ctrl+C | drop the line |
| Ctrl+Z, Ctrl+Y | undo, redo |
| F7 | [pick from the history](#history) |
| F9 | recall a command by its number: 0 is the oldest, as the F7 list numbers them |
| Alt+F7 | clear the history |
| Tab, Ctrl+E | [complete, expand variables](#command-line-completion) |

The readline (bash) keys for the same things work too: Ctrl+A (Home), Ctrl+B and Ctrl+F (Left, Right),
Alt+B and Alt+F (a word left or right), Ctrl+P and Ctrl+N (Up, Down), Ctrl+H (Backspace), Ctrl+D (Delete),
Ctrl+W and Alt+Backspace (delete the word before), Alt+D (delete the word after), Ctrl+U and Ctrl+K (delete to the start or end).
Ctrl+E stays expand variables.

### Syntax highlighting

The command line is coloured as you type:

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
cmd's own line editor (`RADLINE=1`) isn't coloured: it echoes the keys itself, so RadLine doesn't see them as they are typed.

### History

F7 shows the command history in a list, as cmd's own editor does: Up, Down, Page Up, Page Down, Home and End move,
Enter puts the command on the line to edit or run, and Esc closes the list.

With `RAD_HISTORY_PIPE` set, F7 runs that program instead, with the command history as its input.
The line it outputs replaces the command line. For example, with [fzf](https://github.com/junegunn/fzf):
```
set RAD_HISTORY_PIPE=fzf --tac
```
The program gets the current line in `RAD_LINE`, and `%RAD_LINE%` in the command is replaced with it when F7 runs it,
so fzf can start searching for what has been typed (in a batch file, write `%%RAD_LINE%%`):
```
set RAD_HISTORY_PIPE=fzf --tac --query="%RAD_LINE%"
```

`RadLineHistory.ps1`, in the install folder, prints a cmd's history, oldest first.
RadLine serves it on the named pipe `\\.\pipe\radline.<pid>` to the same user only.
It is the history of the line editor `RADLINE` selects: RadLine's own, or cmd's (as `doskey /history` shows it).
With no `-Id` it reads the history of the cmd it was started from. `-List` shows the cmds running RadLine.
```
powershell -NoProfile -ExecutionPolicy Bypass -File "%APPDATA%\Radsoft\RadLine\RadLineHistory.ps1"
powershell -NoProfile -ExecutionPolicy Bypass -File "%APPDATA%\Radsoft\RadLine\RadLineHistory.ps1" -Id 1234
```
As a `doskey` macro, `$*` passes the rest of the line on, so the output can be piped or redirected (`hist | clip`, `hist > hist.txt`)
and options given (`hist -List`). Without it the rest of the line is dropped and the history goes to the console:
```
doskey hist=powershell -NoProfile -ExecutionPolicy Bypass -File "%APPDATA%\Radsoft\RadLine\RadLineHistory.ps1" $*
```

Auto terminate batch file
-------------------------

`set RADLINE_AUTO_TERMINATE_BATCH=1` answers `y` to the `Terminate batch job (Y/N)?` prompt.
It works in any language: the prompt and the letter for yes come from cmd's own messages, as cmd shows them.

Expand tilde
------------

A `~` at the start of an argument, followed by `\`, a space, a quote or the end of the line, is expanded to `%USERPROFILE%`.
For example `dir ~\Documents`. To turn it off: `set RADLINE_TILDE=0`.

Private variables
-----------------

Variables whose names begin with `_`, and RadLine's own settings (`RADLINE`, `RADLINE_...`), belong to cmd:
the programs it starts don't get them. Use them for your own batch files and settings, e.g. `set _PROJECT=C:\work`,
without them reaching every program, or another cmd, that you run. Other variables are passed on as usual.

`RADLINE_PRIVATE_PREFIX` lists the beginnings, separated by `;`, in any case. It is `_;RADLINE` when it isn't set:
- `set RADLINE_PRIVATE_PREFIX=_;RADLINE;MY_` also keeps `MY_...` variables in cmd
- `set RADLINE_PRIVATE_PREFIX=_` passes the `RADLINE` settings on
- `set RADLINE_PRIVATE_PREFIX=;` passes every variable on

The cmds that cmd starts to do part of its own work do get them, so these see them:
- the cmd that `for /f` runs its `('command')` in: `for /f %a in ('set _') do ...`, and a program run that way
- the cmd that runs a cmd command on either side of a pipe: `set _ | findstr _`, `echo hello | set _`

A program on either side of a pipe, e.g. the `findstr`, doesn't.

Some programs read a variable beginning with `_`, e.g. `_NT_SYMBOL_PATH` for the debuggers, `_CL_` for the
compiler and `_JAVA_OPTIONS` for Java: to pass them on, leave `_` out, e.g. `set RADLINE_PRIVATE_PREFIX=RADLINE`.
A program cmd opens through Windows, e.g. a document or one that runs as administrator, gets every variable.

A cmd you start from cmd, e.g. `cmd` or a `.bat` run with `cmd /c`, doesn't get the `RADLINE` settings either:
if AutoRun loads RadLine into it, it starts with the defaults, even for settings saved in Windows' own
environment variables, until you set them in it. Leave `RADLINE` out of `RADLINE_PRIVATE_PREFIX` to pass them on.

Pre and post command execution
------------------------------

The contents of the environment variable `RADLINE_PRE` are run before each command,
and the contents of `RADLINE_POST` after it.

For example:
```
set RADLINE_PRE=echo Start
set RADLINE_POST=if errorlevel 1 echo Error: %^ERRORLEVEL%
```
The `^` stops `set` expanding `%ERRORLEVEL%` straight away.
In a batch file use `%%ERRORLEVEL%%` instead.

They are given to cmd as three separate lines:
```
@echo off&<RADLINE_PRE>
<the command>
@echo on&<RADLINE_POST>
```
Each line is expanded just before it runs, so:
- `%ERRORLEVEL%` in `RADLINE_POST` is the error level of the command.
- Variables set by `RADLINE_PRE` can be used in the command.
- The command is run exactly as typed.
- The post command still runs after Ctrl+C stops the command.
- A command over several lines (ending in `(` or `^`) gets the pre command before it,
  and the post command after its last line.

`echo off` hides the prompt cmd would print before each of the extra lines.
The post command line puts echo back as it was: RadLine follows the `echo off` and `echo on` commands you type at the prompt,
as cmd doesn't say whether echo is on.
Echo turned off some other way, such as by a `doskey` macro, is turned back on.

A command starting with a space doesn't get the pre and post commands.

### Joined into one line

`set RADLINE_PREPOST_LINES=0` joins them into one line instead, `(pre)&(command)&(post)`.
This keeps echo as it is, but the whole line is expanded before the command runs,
so `%ERRORLEVEL%` in `RADLINE_POST` would be the error level of the previous command.
Use a batch file then, as its contents are expanded when it runs.

For example, `RadLinePost.bat`:
```
@if %ERRORLEVEL% neq 0 echo Error: %ERRORLEVEL%
@exit /b %ERRORLEVEL%
```
```
set RADLINE_POST=%USERPROFILE%\RadLinePost.bat
```
The `exit /b %ERRORLEVEL%` keeps the error level of the command.
A command that can't be safely joined (such as one over several lines) runs without them.

Dynamic environment variables
-----------------------------

These are worked out each time they are used:

| Variable | Value |
|----------|-------|
| `%[command]%` | the output of the command, with its lines joined by `;`. For example `%[git rev-parse --short HEAD]%` |
| `%{lua}%` | the value of the [Lua code](#lua-code). For example `%{1024 * 1024}%` |
| `%{@NAME}%` | the value of the [Lua code in the variable `NAME`](#lua-code), which can contain `%` and `:` |
| `%__PID__%` | the process id of the cmd process |
| `%__TICK__%` | milliseconds since Windows started |
| `%__CPI__%`, `%__CPO__%` | the console's input and output code pages |
| `%__USERCD__%` | the current folder, with `%USERPROFILE%` shown as `~` |
| `%__GITROOT__%` | the root folder of the git repository the current folder is in |
| `%__GITREPO__%` | the name of that folder |
| `%__GITDIR__%` | its git folder, usually `%__GITROOT__%\.git` |
| `%__GITBRANCH__%` | the current git branch, or the commit when it is detached (the branch being rebased during a rebase) |
| `%__GITCOMMIT__%` | the short commit of `HEAD` |
| `%__GITSTATE__%` | what is in progress: `REBASING`, `AM`, `MERGING`, `CHERRY-PICKING`, `REVERTING` or `BISECTING` |
| `%__GITUPSTREAM__%` | the branch's upstream, such as `origin/main` |
| `%__GITREMOTE__%` | the URL of the upstream's remote, or of `origin` |
| `%__GITSTASH__%` | the number of stashes |
| `%__CONSOLEWIDTH__%`, `%__CONSOLEHEIGHT__%` | the size of the console window |
| `%RADLINE_DIR%` | the folder RadLine is installed in, with its scripts (`RadLine.dll` is in its `AMD64` or `x86` folder) |
| `%RADLINE_LOADED%` | `1` when RadLine is loaded |

The `__` variables come from the files in [Env](Env), one per topic (`git.lua` has the `__GIT` ones).
The git ones are read from the files in `.git`, without running git, so they are quick.
They are empty when they don't apply, such as outside a repository or with no stashes, so give them a [default](#default-values) where that matters: `%__GITSTATE__??clean%`.
Your own `Env` files can call `GitInfo(folder)` for the same information about any folder.
Add, change or turn them off as shown in [Customizing](#customizing).

### Lua code

`%{lua}%` is the value of the Lua code: an expression, or statements that `return` it.
```
echo %{string.rep("-", 40)}%
echo Run %{n = (n or 0) + 1 return n}%
echo %{os.getenv("NUMBER_OF_PROCESSORS") * 2}%
```
- What the code sets lasts for the life of the cmd, so the second line counts up each time it runs.
  It can read RadLine's own globals, such as `env`, but not change them.
- `nil` or `false` leaves the variable unset, so a [default](#default-values) can follow: `%{x}??none%`.
- An error is shown, and the variable is left unset.
- The code can't contain `%`, which ends the variable, or `:`, after which cmd doesn't pass the rest on.
  For those, put the code in a variable and use `%{@NAME}%`:
  ```
  set today=os.date("%Y-%m-%d")
  echo %{@today}%
  ```
  In a batch file, write each `%` in the `set` as `%%`.
  `%{@NAME}%` is unset when `NAME` is, so a default can follow: `%{@NAME}??none%`.
- For more than a line, add a variable in an `Env` file instead (see [Customizing](#customizing)).
- When the variable is left unset at the prompt, cmd leaves its text in the line, so a `<`, `>`, `|` or `&` in the code acts as an operator:
  `%{x > 1}%` would write to a file named `1`.
- Not with delayed expansion (`!{lua}!`): cmd doesn't ask RadLine for those.

### Default values

`%NAME??default%` is the value of `NAME`, or `default` when `NAME` is unset or empty:
```
echo Building %CONFIG??Release%
set OUT=%OUTDIR??C:\build%
```
- It works for any variable: `%__GITBRANCH__??none%`, `%[git describe]??untagged%`, `%{x}??none%`.
- The default is used as it is, it isn't expanded: `%A??%B%%` doesn't work.
- Escape `&`, `|`, `<` and `>` in the default with `^`, as in any variable's value: `%TITLE??Tom ^& Jerry%`.
- Not with delayed expansion (`!NAME??default!`) or for batch file arguments (`%1`): cmd doesn't ask RadLine for those.
- An empty default (`%NAME??%`) is the same as no default: Windows can't tell an empty variable from an unset one.

Building
--------

Clone with the submodules (`git clone --recursive`), then open `RadLine.sln` in Visual Studio 2026,
or package it from the command line:
```
package.bat                              x64 and Win32, Release: RadLine.zip and RadLineSetup.exe with both
package.bat x64 -p:Lua=C:\Lua\lua.exe    only x64 in RadLine.zip, and run the tests first
```
The tests need a 64-bit Lua 5.4 `lua.exe`. [tests\luahost.c](tests/luahost.c) is a small one, built against RadLine's own Lua:
```
cl /I Lua tests\luahost.c Lua\Binx64\Lua54.lib /Fe:lua.exe
```
Put `Lua\Binx64\Lua54.dll` beside it.

The installer is made with [Inno Setup 6](https://jrsoftware.org/isinfo.php) from [RadLine.iss](RadLine.iss), if it is installed. `-p:Installer=false` skips it.

GitHub builds and tests every push and pull request ([build.yml](.github/workflows/build.yml)).
Pushing a tag starting with `v` also makes a release with `RadLine.zip` and `RadLineSetup.exe`:
```
git tag v261219
git push origin v261219
```

Dependencies
------------

+ ![minhook](https://img.shields.io/badge/minhook-a29d6c5-blue) [![Minhook](https://img.shields.io/github/commits-since/m417z/minhook/a29d6c5)](https://github.com/m417z/minhook/commits/multihook/)
+ [RadReadConsole](https://github.com/RadAd/RadReadConsole) - RadLine's line editor
+ [Lua](https://www.lua.org/) 5.4
