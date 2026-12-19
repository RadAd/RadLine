@echo off
rem Packages RadLine into RadLine.zip with Package.proj, which has the details.
rem   package.bat                                x64 and Win32, Release
rem   package.bat x64                            x64 only
rem   package.bat x64 -p:Lua=C:\Lua\lua.exe      and run the tests first
rem Words that don't start with - or / are platforms; the rest goes to MSBuild.
setlocal
rem Before any shift: shift moves %0 too
set "HERE=%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" echo vswhere.exe not found: install Visual Studio>&2& exit /b 1
set "MSBUILD="
rem "call" so the quoted path isn't the first thing for /f's cmd sees
for /f "usebackq delims=" %%i in (`call "%VSWHERE%" -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do if not defined MSBUILD set "MSBUILD=%%i"
if not defined MSBUILD echo MSBuild not found by vswhere>&2& exit /b 1

rem Take the leading platform words off the command line and pass the rest to MSBuild as it is
rem (cmd would split -p:Name=Value at the "=" if each argument went through %1).
set "PLATFORMS="
set REST=%*
:platforms
if [%1] == [] goto :run
set "P=%~1"
if "%P:~0,1%" == "-" goto :run
if "%P:~0,1%" == "/" goto :run
rem Any other word is a platform (Package.proj rejects unknown ones); x86 is Win32
if /i "%P%" == "x64" set "P=x64"
if /i "%P%" == "Win32" set "P=Win32"
if /i "%P%" == "x86" set "P=Win32"
if defined PLATFORMS (set "PLATFORMS=%PLATFORMS%+%P%") else set "PLATFORMS=%P%"
call set REST=%%REST:*%~1=%%
shift
goto :platforms

:run
rem "+" joins platforms: MSBuild splits -p: values at ";" and ","
if defined PLATFORMS set REST=-p:Platforms=%PLATFORMS% %REST%
"%MSBUILD%" "%HERE%Package.proj" -nologo -v:minimal %REST%
