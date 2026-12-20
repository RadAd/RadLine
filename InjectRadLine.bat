@echo off
rem Loads RadLine into the cmd that runs this. Call it from your cmd startup script, or from cmd's
rem AutoRun (the installer adds it there):
rem   call "%APPDATA%\Radsoft\RadLine\InjectRadLine.bat"
rem The package has RadLine's binaries for each kind of cmd in a folder named as its
rem %PROCESSOR_ARCHITECTURE%: AMD64 for 64-bit cmd, x86 for 32-bit cmd. In a build folder
rem (Bin\x64Release) they are beside this file.
setlocal
set "RADLINE_BIN=%~dp0%PROCESSOR_ARCHITECTURE%"
if not exist "%RADLINE_BIN%\RadLine.dll" set "RADLINE_BIN=%~dp0."
if not exist "%RADLINE_BIN%\RadLine.dll" (
    echo RadLine: no RadLine.dll for %PROCESSOR_ARCHITECTURE% in %~dp0>&2
    exit /b 1
)
rem "-" is the parent of RLoadDll: this cmd. /d so RadLine.dll finds Lua54.dll beside it.
"%RADLINE_BIN%\RLoadDll.exe" /d - "%RADLINE_BIN%\RadLine.dll" > NUL
endlocal & exit /b %ERRORLEVEL%
